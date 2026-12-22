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

    fclose(fent);
    return 0;
}
