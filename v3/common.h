/*
 * common.h - Définitions communes à toutes les versions
 */

#ifndef COMMON_H
#define COMMON_H

#define MAX_CLIENTS   20
#define BUFFER_SIZE   2048
#define PSEUDO_SIZE   32

/* Structure représentant un client connecté */
typedef struct {
    int  fd;                    /* Descripteur de socket */
    char pseudo[PSEUDO_SIZE];   /* Pseudo de l'utilisateur */
    int  socket_num;            /* Numéro de slot (0..MAX_CLIENTS-1) */
    int  active;                /* 1 = connecté, 0 = libre */
} Client;

#endif /* COMMON_H */
