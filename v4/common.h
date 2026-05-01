/*
 * common.h - Version 4 : Définitions avec salons
 */

#ifndef COMMON_H
#define COMMON_H

#define MAX_CLIENTS   20
#define MAX_ROOMS     10
#define MAX_ROOM_MEMBERS 20
#define BUFFER_SIZE   4096
#define PSEUDO_SIZE   32
#define ROOM_NAME_SIZE 64

/* Structure client */
typedef struct {
    int  fd;
    char pseudo[PSEUDO_SIZE];
    int  socket_num;
    int  active;
    int  room_id;   /* -1 = pas dans un salon */
} Client;

/* Structure salon */
typedef struct {
    char name[ROOM_NAME_SIZE];
    int  active;
    int  members[MAX_ROOM_MEMBERS]; /* slots des membres */
    int  member_count;
} Room;

#endif /* COMMON_H */
