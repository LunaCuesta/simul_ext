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
static inline int BuscaFich(const EXT_ENTRADA_DIR *directorio, const char *nombre)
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

        printf("Error: unknown command '%s'\n", orden);
    }

    fclose(fent);
    return 0;
}
