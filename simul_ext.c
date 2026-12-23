/*
 * simul_ext.c - Very simplified Linux ext file system simulator.
 *
 * Partition layout (100 blocks of 512 bytes):
 *   block 0      superblock
 *   block 1      block and inode bytemaps
 *   block 2      inode list
 *   block 3      directory
 *   blocks 4-99  data
 */
#include <stdio.h>
#include <string.h>
#include "headers.h"

#define PARTITION_FILE "particion.bin"
#define LONGITUD_COMANDO 100

/*
 * Splits a command line into command and up to two arguments.
 * Missing parts are left as empty strings.
 */
static void SepararComando(char *linea, char **orden, char **arg1, char **arg2)
{
    const char *sep = " \t\r\n";
    static char vacio[] = "";

    *orden = strtok(linea, sep);
    *arg1 = strtok(NULL, sep);
    *arg2 = strtok(NULL, sep);

    if (*orden == NULL) *orden = vacio;
    if (*arg1 == NULL) *arg1 = vacio;
    if (*arg2 == NULL) *arg2 = vacio;
}

/* info: shows the superblock */
static void Info(const EXT_SIMPLE_SUPERBLOCK *sb)
{
    printf("Block size:  %u bytes\n", sb->s_block_size);
    printf("Inodes:      %u (free: %u)\n", sb->s_inodes_count, sb->s_free_inodes_count);
    printf("Blocks:      %u (free: %u)\n", sb->s_blocks_count, sb->s_free_blocks_count);
    printf("First data block: %u\n", sb->s_first_data_block);
}

/* bytemaps: whole inode bytemap and first 25 entries of the block bytemap */
static void Printbytemaps(const EXT_BYTE_MAPS *bm)
{
    int i;

    printf("Inodes:      ");
    for (i = 0; i < MAX_INODOS; i++)
        printf("%d ", bm->bmap_inodos[i]);
    printf("\nBlocks 0-24: ");
    for (i = 0; i < 25; i++)
        printf("%d ", bm->bmap_bloques[i]);
    printf("\n");
}

/*
 * Looks for a file by name (case sensitive).
 * Returns its directory index, or -1 if it does not exist.
 * Entry 0 ('.') is skipped, so it can never be renamed or removed.
 */
static int BuscaFich(const EXT_ENTRADA_DIR *directorio, const char *nombre)
{
    int i;

    for (i = 1; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo != NULL_INODO &&
            strncmp(directorio[i].dir_nfich, nombre, LEN_NFICH) == 0 &&
            strlen(nombre) < LEN_NFICH)
            return i;
    }
    return -1;
}

/* dir: lists every file with its size, inode and data blocks */
static void Directorio(const EXT_ENTRADA_DIR *directorio,
                       const EXT_BLQ_INODOS *inodos)
{
    int i, j;

    for (i = 1; i < MAX_FICHEROS; i++) {
        unsigned short int n = directorio[i].dir_inodo;
        const EXT_SIMPLE_INODE *inodo;

        if (n == NULL_INODO)
            continue;
        inodo = &inodos->blq_inodos[n];

        printf("%-17s size: %-5u inode: %-3u blocks:",
               directorio[i].dir_nfich, inodo->size_fichero, n);
        for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
            if (inodo->i_nbloque[j] != NULL_BLOQUE)
                printf(" %u", inodo->i_nbloque[j]);
        }
        printf("\n");
    }
}

/*
 * rename: changes only the directory entry.
 * Returns 1 if the directory was modified, 0 on error.
 */
static int Renombrar(EXT_ENTRADA_DIR *directorio,
                     const char *antiguo, const char *nuevo)
{
    int pos;

    if (antiguo[0] == '\0' || nuevo[0] == '\0') {
        printf("Usage: rename <old_name> <new_name>\n");
        return 0;
    }
    pos = BuscaFich(directorio, antiguo);
    if (pos < 0) {
        printf("Error: file '%s' not found\n", antiguo);
        return 0;
    }
    if (strlen(nuevo) >= LEN_NFICH) {
        printf("Error: name too long (max %d characters)\n", LEN_NFICH - 1);
        return 0;
    }
    if (BuscaFich(directorio, nuevo) >= 0 || strcmp(nuevo, ".") == 0) {
        printf("Error: '%s' already exists\n", nuevo);
        return 0;
    }

    memset(directorio[pos].dir_nfich, 0, LEN_NFICH);
    strcpy(directorio[pos].dir_nfich, nuevo);
    return 1;
}

/*
 * remove: frees the inode, all its data blocks and the directory entry.
 * Returns 1 if something was modified, 0 on error.
 */
static int Borrar(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
                  EXT_BYTE_MAPS *bm, EXT_SIMPLE_SUPERBLOCK *sb,
                  const char *nombre)
{
    int pos, j;
    unsigned short int n;
    EXT_SIMPLE_INODE *inodo;

    if (nombre[0] == '\0') {
        printf("Usage: remove <name>\n");
        return 0;
    }
    pos = BuscaFich(directorio, nombre);
    if (pos < 0) {
        printf("Error: file '%s' not found\n", nombre);
        return 0;
    }
    n = directorio[pos].dir_inodo;
    inodo = &inodos->blq_inodos[n];

    /* Free every data block (their content does not need to be erased) */
    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
        unsigned short int bloque = inodo->i_nbloque[j];

        if (bloque != NULL_BLOQUE) {
            bm->bmap_bloques[bloque] = 0;
            sb->s_free_blocks_count++;
        }
    }

    /* Free the inode */
    inodo->size_fichero = 0;
    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++)
        inodo->i_nbloque[j] = NULL_BLOQUE;
    bm->bmap_inodos[n] = 0;
    sb->s_free_inodes_count++;

    /* Delete the directory entry */
    memset(directorio[pos].dir_nfich, 0, LEN_NFICH);
    directorio[pos].dir_inodo = NULL_INODO;
    return 1;
}

/* Writes one structure at the start of the given block */
static void GrabarBloque(FILE *fich, int bloque, const void *datos, size_t tam)
{
    if (fseek(fich, (long)bloque * SIZE_BLOQUE, SEEK_SET) != 0 ||
        fwrite(datos, 1, tam, fich) != tam)
        perror("Error writing the partition");
}

/* Saves superblock, bytemaps, inodes and directory to disk */
static void GrabarMetadatos(FILE *fich, const EXT_SIMPLE_SUPERBLOCK *sb,
                            const EXT_BYTE_MAPS *bm,
                            const EXT_BLQ_INODOS *inodos,
                            const EXT_ENTRADA_DIR *directorio)
{
    GrabarBloque(fich, 0, sb, sizeof(*sb));
    GrabarBloque(fich, 1, bm, sizeof(*bm));
    GrabarBloque(fich, 2, inodos, sizeof(*inodos));
    GrabarBloque(fich, 3, directorio, MAX_FICHEROS * sizeof(*directorio));
    fflush(fich);
}

/*print: shows the content of a file, following its blocks in order*/
static void Imprimir(const EXT_ENTRADA_DIR *directorio, const EXT_BLQ_INODOS *inodos, const EXT_DATOS *datos, const char *nombre){
	int  pos, j;
	unsigned int restante;
	const EXT_SIMPLE_INODE *inodo;
	if (nombre[0] == '\0'){
		printf("Usage: print <name>\n");
		return;
	}
	pos = BuscaFich(directorio, nombre);
   	 if (pos < 0) {
        	printf("ERROR: File  %s not found\n", nombre);
        	return;
    	}	
   	 inodo = &inodos->blq_inodos[directorio[pos].dir_inodo];
   	 restante = inodo->size_fichero;          /* bytes still to print */

    	for (j = 0; j < MAX_NUMS_BLOQUE_INODO && restante > 0; j++) {
        	unsigned short int bloque = inodo->i_nbloque[j];
        	unsigned int n;

        	if (bloque == NULL_BLOQUE || bloque >= (MAX_BLOQUES_PARTICION))
        		 break;
        	n = (restante < SIZE_BLOQUE) ? restante : SIZE_BLOQUE;
       		fwrite(datos[bloque].dato, 1, n, stdout);   /* exactly n bytes */
       		restante -= n;
   	 }
   	 printf("\n");
}

/*Returns the first free inode, or -1 if there is none*/
static int PrimerInodoLibre(const EXT_BYTE_MAPS *bm){
	int i;

	for (i=0; i< MAX_INODOS; i++){
		if (bm->bmap_inodos[i]==0)
			return i;
	}
	return -1;
}

/* Returns the first free directory entry (entry 0 is '.'), or -1 */
static int PrimeraEntradaLibre(const EXT_ENTRADA_DIR *directorio)
{
    int i;

    for (i = 1; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo == NULL_INODO)
            return i;
    }
    return -1;
}

/* Returns the first free data block (never blocks 0 to 3), or -1 */
static int PrimerBloqueLibre(const EXT_BYTE_MAPS *bm)
{
    int i;

    for (i = PRIM_BLOQUE_DATOS; i < (MAX_BLOQUES_PARTICION); i++) {
        if (bm->bmap_bloques[i] == 0)
            return i;
    }
    return -1;
}

/* copy: duplicates a file (new inode, new data blocks, new directory entry).
 Returns 1 if the partition was modified, 0 on error.*/
static int Copiar(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
                  EXT_BYTE_MAPS *bm, EXT_SIMPLE_SUPERBLOCK *sb,
                  EXT_DATOS *datos, FILE *fich,
                  const char *origen, const char *destino)
{
    int pos_orig, ino, ent, j, necesarios, libres;
    EXT_SIMPLE_INODE *orig, *nuevo;


    if (origen[0] == '\0' || destino[0] == '\0') {
        printf("Usage: copy <source> <destination>\n");
        return 0;
    }
    pos_orig = BuscaFich(directorio, origen);
    if (pos_orig < 0) {
        printf("ERROR: File %s not found\n", origen);
        return 0;
    }
    if (strlen(destino) >= LEN_NFICH) {
        printf("ERROR: name too long (max %d characters)\n", LEN_NFICH - 1);
        return 0;
    }
    if (BuscaFich(directorio, destino) >= 0 || strcmp(destino, ".") == 0) {
        printf("ERROR: File  %s already exists\n", destino);
        return 0;
    }
    ino = PrimerInodoLibre(bm);
    ent = PrimeraEntradaLibre(directorio);
    if (ino < 0 || ent < 0) {
        printf("ERROR: no free inode or directory entry\n");
        return 0;
    }

    /* Count blocks needed and free blocks BEFORE changing anything */
    orig = &inodos->blq_inodos[directorio[pos_orig].dir_inodo];
    necesarios = 0;
    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
        if (orig->i_nbloque[j] != NULL_BLOQUE)
            necesarios++;
    }
    libres = 0;
    for (j = PRIM_BLOQUE_DATOS; j < (MAX_BLOQUES_PARTICION); j++) {
        if (bm->bmap_bloques[j] == 0)
            libres++;
    }
    if (libres < necesarios) {
        printf("ERROR: not enough free blocks\n");
        return 0;
    }

    /* New inode: same size, all pointers empty, marked as busy */
    nuevo = &inodos->blq_inodos[ino];
    nuevo->size_fichero = orig->size_fichero;
    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++)
        nuevo->i_nbloque[j] = NULL_BLOQUE;
    bm->bmap_inodos[ino] = 1;
    sb->s_free_inodes_count--;

    /* Copy each block, in order, into the first free block */
    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
        unsigned short int b_orig = orig->i_nbloque[j];
        int b_nuevo;

        if (b_orig == NULL_BLOQUE)
            break;
        b_nuevo = PrimerBloqueLibre(bm);
        bm->bmap_bloques[b_nuevo] = 1;       /* mark it BEFORE the next search */
        sb->s_free_blocks_count--;
        nuevo->i_nbloque[j] = (unsigned short int)b_nuevo;
        memcpy(&datos[b_nuevo], &datos[b_orig], SIZE_BLOQUE);
        
	 GrabarBloque(fich, b_nuevo, &datos[b_nuevo], SIZE_BLOQUE);
    }

    /* Directory entry */
    memset(directorio[ent].dir_nfich, 0, LEN_NFICH);
    strcpy(directorio[ent].dir_nfich, destino);
    directorio[ent].dir_inodo = (unsigned short int)ino;
    return 1;
}

int main(void)
{
    EXT_SIMPLE_SUPERBLOCK ext_superblock;
    EXT_BYTE_MAPS ext_bytemaps;
    EXT_BLQ_INODOS ext_blq_inodos;
    EXT_ENTRADA_DIR directorio[MAX_FICHEROS];
    EXT_DATOS memdatos[MAX_BLOQUES_DATOS];
    /* The whole partition. The parentheses matter: the macro is a sum */
    EXT_DATOS datosfich[(MAX_BLOQUES_PARTICION)];
    FILE *fent;
    size_t leidos;
    char linea[LONGITUD_COMANDO];
    char *orden, *argumento1, *argumento2;

    /* Read the whole partition into memory in one go */
    fent = fopen(PARTITION_FILE, "r+b");
    if (fent == NULL) {
        perror("Cannot open " PARTITION_FILE);
        return 1;
    }
    leidos = fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, fent);
    if (leidos != (size_t)(MAX_BLOQUES_PARTICION)) {
        fprintf(stderr, "Error: %s is incomplete or unreadable\n", PARTITION_FILE);
        fclose(fent);
        return 1;
    }

    /* Copy each block into its structure */
    memcpy(&ext_superblock, &datosfich[0], SIZE_BLOQUE);
    memcpy(&ext_bytemaps, &datosfich[1], SIZE_BLOQUE);
    memcpy(&ext_blq_inodos, &datosfich[2], SIZE_BLOQUE);
    /* The directory is smaller than a block: copy only its size */
    memcpy(directorio, &datosfich[3], sizeof(directorio));
    memcpy(memdatos, &datosfich[PRIM_BLOQUE_DATOS], sizeof(memdatos));

    /* Command loop */
    for (;;) {
        printf(">> ");
        fflush(stdout);
        if (fgets(linea, sizeof(linea), stdin) == NULL)
            break;                      /* end of input */

        /* Discard the whole line if it does not fit in the buffer */
        if (strchr(linea, '\n') == NULL && !feof(stdin)) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF)
                ;
            printf("Error: command too long\n");
            continue;
        }

        SepararComando(linea, &orden, &argumento1, &argumento2);
        if (orden[0] == '\0')
            continue;

        if (strcmp(orden, "exit") == 0)
            break;

        if (strcmp(orden, "info") == 0) {
            Info(&ext_superblock);
            continue;
        }

        if (strcmp(orden, "bytemaps") == 0) {
            Printbytemaps(&ext_bytemaps);
            continue;
        }

        if (strcmp(orden, "dir") == 0) {
            Directorio(directorio, &ext_blq_inodos);
            continue;
        }

        if (strcmp(orden, "rename") == 0) {
            if (Renombrar(directorio, argumento1, argumento2))
                GrabarMetadatos(fent, &ext_superblock, &ext_bytemaps,
                                &ext_blq_inodos, directorio);
            continue;
        }

        if (strcmp(orden, "remove") == 0) {
            if (Borrar(directorio, &ext_blq_inodos, &ext_bytemaps,
                       &ext_superblock, argumento1))
                GrabarMetadatos(fent, &ext_superblock, &ext_bytemaps,
                                &ext_blq_inodos, directorio);
            continue;

        }
	
	if (strcmp(orden, "print") == 0 || strcmp(orden, "imprimir") == 0) {
        	Imprimir(directorio, &ext_blq_inodos, datosfich, argumento1);
        	continue;
        }	
	
	if (strcmp(orden, "copy") == 0 || strcmp(orden, "Copy") == 0) {
            if (Copiar(directorio, &ext_blq_inodos, &ext_bytemaps,
                       &ext_superblock, datosfich, fent, argumento1, argumento2))
                GrabarMetadatos(fent, &ext_superblock, &ext_bytemaps,
                                &ext_blq_inodos, directorio);
            continue;
        }

        printf("Error: unknown command '%s'\n", orden);
    }

    fclose(fent);
    return 0;
}
