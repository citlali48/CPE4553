#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include "libTinyFS.h"
#include "libDisk.h"
#include "tinyFS.h"

//4 block types
#define SUPERBLOCK 1 
#define INODE_BLOCK 2
#define DATA_BLOCK 3 //file extent
#define FREE_BLOCK 4

//holds metadata
typedef struct DynamicResourceTable {
    fileDescriptor id;
    int inodeBlock; //block num holding inode data
    int fp; //filepointer
    struct DynamicResourceTable *next;
} DynamicResourceTable;

//other vars
#define MAGIC_NUMBER 0x44
int curMounted = -1; //when somethings mounted change set to fd, check this on each mount to ensure no more than one
DynamicResourceTable *resTable = NULL;
int nextFd = 0; //to iterate through resource table, and keep loink

//block formatting, byte 3 always empty, byte 2 for linked list
void formatBlock(char *block, char type, char next){
    memset(block, 0, BLOCKSIZE); //set block to all 0s
    block[0] = type;
    block[1] = MAGIC_NUMBER;
    block[2] = next;
}

DynamicResourceTable *findTableEntry(fileDescriptor fd){
    DynamicResourceTable *cur = resTable; //temp for going through entries
    while(cur != NULL){
        if(cur->id == fd){
            return cur; //return table at etnry
        }
        cur = cur->next;
    }

    return NULL;
}

//finds first free block in free blocks link list, adjust superblock pointer to next start free blocks chain, send block num of free back
int findFreeBlock(void){
    char superBlock[BLOCKSIZE];
    char freeBlock[BLOCKSIZE];
    int freeBlockNum;
    //reading super block
    if(readBlock(curMounted, 0, superBlock) < 0){
        return -1;
    }
    freeBlockNum = superBlock[4];
    //no free blocks
    if(freeBlockNum == 0){
        return -1;
    }
    //read free block
    if(readBlock(curMounted, freeBlockNum, freeBlock) < 0){
        return -1;
    }
    //byte 4 in super points to free list blocks, byte 2 is next free block
    superBlock[4] = freeBlock[2];
    if(writeBlock(curMounted, 0, superBlock) < 0){ //write superblock back
        return -1;
    }

    return freeBlockNum;
}

//like free() block and add back to free block list
int freeBlock(int blockNum){
    char superBlock[BLOCKSIZE];
    char block[BLOCKSIZE];
    //reading superblock
    if(readBlock(curMounted, 0, superBlock) < 0){
        return -1;
    }
    //make new free block point to beginning of free list and set superblock free list to this block
    formatBlock(block, FREE_BLOCK, superBlock[4]);
    if(writeBlock(curMounted, blockNum, block) > 0){
        return -1;
    }

    superBlock[4] = blockNum;
    if(writeBlock(curMounted, 0, superBlock) > 0){
        return -1;
    }
    
    return 0;
}

//free entire lninked list of data blocks
int freeBlocks(int blockNum){
    char block[BLOCKSIZE];
    int curBlock = blockNum;
    int nextBlock;

    while(curBlock != 0){
        if(readBlock(curMounted, curBlock, block) < 0){
            return -1;
        }
        nextBlock = block[2]; //linked list/ptr field, temp before free
        //actually free the block
        if(freeBlock(curBlock) < 0){
            return -1;
        }
        curBlock = nextBlock;
    }
}

/* Makes a blank TinyFS file system of size nBytes on the unix file specified by 
‘filename’. This function should use the emulated disk library to open the specified 
unix file, and upon success, format the file to be a mountable disk. This includes 
initializing all data to 0x00, setting magic numbers, initializing and writing the 
superblock and free blocks. Must return a specified success/error code. */ 
int tfs_mkfs(char *filename, int nBytes){
    int diskNum;
    char block[BLOCKSIZE] = {0}; //init block of all 0s

    diskNum = openDisk(filename, nBytes);
    if(diskNum < 0){
        return -1; //open disk error
    }

    //format superblock at block 0, make sure all blocks follow format from desc
    formatBlock(block, SUPERBLOCK, 0); //don't have inode yet so 0 for now?
    block[4] = 1; //points to first free block (block 1)
    if(writeBlock(diskNum, 0, block) < 0){ //write superblock to disk
        closeDisk(diskNum);
        return -1;
    }
    
    //then format free blocks, linked list in byte 2 field
    int numBlocks = nBytes / BLOCKSIZE;
    for(int i = 1; i < numBlocks; i++){
        if(i == (numBlocks - 1)){ //last block, no pointer/link
            formatBlock(block, FREE_BLOCK, 0);
        } else {
            formatBlock(block, FREE_BLOCK, i + 1);
        }
        //actually write 0's block to disk
        if(writeBlock(diskNum, i, block) < 0){
            closeDisk(diskNum);
            return -1;
        }
        
    }
    //note: free block pointer at byte 4 in superblock
    closeDisk(diskNum);
    return 0;
}
 
/* tfs_mount(char *diskname) “mounts” a TinyFS file system located within ‘diskname’.
 tfs_unmount(void) “unmounts” the currently mounted file system. As part of the mount 
 operation, tfs_mount should verify the file system is the correct type. In TinyFS, 
 only one file system may be mounted at a time. Use tfs_unmount to cleanly unmount 
 the currently mounted file system. Must return a specified success/error code. */ 
int tfs_mount(char *diskname){
    char block[BLOCKSIZE];

    //only one fs can be mounted at a time
    if(curMounted != -1){
        return -1;
    }
    //fs already exists in disk so nBytes = 0
    if((curMounted = openDisk(diskname, 0)) < 0){
        curMounted = -1;
        return -1;
    }
    //reading suberblock
    if((readBlock(curMounted, 0, block)) < 0){
        closeDisk(curMounted);
        curMounted = -1;
        return - 1;
    }

    //verify correct file system block type, and formatting w/magic num
    if(block[0] != SUPERBLOCK || block[1] != MAGIC_NUMBER){
        closeDisk(curMounted);
        curMounted = -1;
        return -1;
    }

    return 0;
}

//self explanatory
int tfs_unmount(void){
    //nothing to unmount?
    if(curMounted == -1){
        return -1;
    }

    if(closeDisk(curMounted) < 0){
        return -1;
    }
    //reset resourcetable
    //freeBlocks();
    curMounted = -1;
    return 0;
}
 
/* Creates or Opens a file for reading and writing on the currently mounted file 
system. Creates a dynamic resource table entry for the file, and returns a file 
descriptor (integer) that can be used to reference this entry while the filesystem 
is mounted. */ 
fileDescriptor tfs_openFile(char *name){
    int block[BLOCKSIZE]; //block buff
    int inodeBuff[BLOCKSIZE];
    int newInode;
    DynamicResourceTable *newEntry;

    //check if have mounted disk
    if(curMounted == -1){
        return -1;
    }

    //check if file name <= 10 alphanumeric char
    int nameLen = strlen(name);
    if(nameLen < 1 || nameLen > 10){ //check if no name too
        return -1;
    }
    //check each char is alphamumerical
    for(int i = 0; i < nameLen; i++){
        if(!isalnum(name[i])){
            return -1;
        }
    }

    //next get inode metadata
    if(readBlock(curMounted, 0, block) < 0){
        return -1;
    }
    int inodeBlockNum = block[2]; //byte 2 of superblock holds inode
    //iterate through inode linke list
    while(inodeBlockNum != 0){
        if(readBlock(curMounted, inodeBlockNum, inodeBuff) < 0){
            return -1;
        }
        if(strcmp(inodeBuff[7], name) == 0){ //name at byte 7
            break;
        }

        inodeBlockNum = inodeBuff[2]; //get next inode
    }
    //no existing inode
    if(inodeBlockNum == 0){
        newInode = findFreeBlock();
        if(newInode < 0){ //no free blocks left
            return -1; 
        }
        //new inode block points to first inode in linked list
        formatBlock(inodeBuff, INODE_BLOCK, block[2]);

        inodeBuff[4] = 0;
        inodeBuff[5] = 0; //format for inode, top file byte
        inodeBuff[6] = 0; //low file byte
        //copy name to inode bock
        strcpy(&inodeBuff[7], name);
        if(writeBlock(curMounted, newInode, inodeBuff) < 0){
            return -1;
        }
        //update superblock as well
        block[2] = newInode;
        if(writeBlock(curMounted, 0, block) < 0){
            return -1;
        }
        inodeBlockNum = newInode;
    }
    //make resource table entry
    newEntry = malloc(sizeof(DynamicResourceTable));
    newEntry->id = nextFd;
    newEntry->inodeBlock = inodeBlockNum;
    newEntry->fp = 0;
    newEntry->next = resTable;
    resTable = newEntry; //point to new entry begginning
    nextFd++;
    
    return newEntry->id;
}
 
/* Closes the file, de-allocates all system resources, and removes table entry */ 
int tfs_closeFile(fileDescriptor FD); 
 
/* Writes buffer ‘buffer’ of size ‘size’, which represents an entire file’s content, 
to the file system. Previous content (if any) will be completely lost. Sets the file 
pointer to 0 (the start of file) when done. Returns success/error codes. */ 
int tfs_writeFile(fileDescriptor FD,char *buffer, int size); 
 
/* deletes a file and marks its blocks as free on disk. */ 
int tfs_deleteFile(fileDescriptor FD); 
 
/* reads one byte from the file and copies it to buffer, using the current file 
pointer location and incrementing it by one upon success. If the file pointer is 
already past the end of the file then tfs_readByte() should return an error and not
 increment the file pointer. */ 
int tfs_readByte(fileDescriptor FD, char *buffer); 
 
/* change the file pointer location to offset (absolute). Returns success/error codes.*/ 
int tfs_seek(fileDescriptor FD, int offset); 
 

//Additional funcs to implement:
/* this function allows the user to see a map of all blocks with the non-free 
blocks clearly designated. You can return this as a linked list or a bit map 
which you can use to display the map with */ 
tfs_displayFragments(); 

/* moves blocks such that all free blocks are contiguous at the end of the 
disk. This should be verifiable with the tfs_displayFraments() function */ 
tfs_defrag(); 

/* Renames a file.  New name should be passed in. File has to be open. */ 
tfs_rename(fileDescriptor FD, char* newName); 

/* lists all the files and directories on the disk, print the list to stdout
 -- Note: if you don’t have hierarchical directories, this just reads the root directory aka “all files” */ 
tfs_readdir(); 
