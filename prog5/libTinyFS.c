#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include "libTinyFS.h"
#include "libDisk.h"
#include "TinyFS_errno.h"

//4 block types
#define SUPERBLOCK 1 
#define INODE_BLOCK 2
#define DATA_BLOCK 3 //file extent
#define FREE_BLOCK 4

/* for inode formatting, chose:
- 2 byte file size in bytes 5 and 6
- and 10 bytes for the filanema 7-17, cuz 10 character + /0
*/
#define FILE_SIZE_HIGHRANGE 5
#define FILE_SIZE_LOWRANGE 6
#define FILENAME_START 7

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
        return ERR_DISK_READ;
    }
    freeBlockNum = superBlock[4];
    printf("DEBUGGING: free linked list head is block %d\n", (unsigned char)freeBlockNum);
    //no free blocks
    if(freeBlockNum == 0){
        return ERR_NO_FREE_BLOCKS;
    }
    //read free block
    if(readBlock(curMounted, freeBlockNum, freeBlock) < 0){
        return ERR_DISK_READ;
    }
    //byte 4 in super points to free list blocks, byte 2 is next free block
    superBlock[4] = freeBlock[2];
    if(writeBlock(curMounted, 0, superBlock) < 0){ //write superblock back
        return ERR_DISK_WRITE;
    }

    return freeBlockNum;
}

//like free() block and add back to free block list
int freeBlock(int blockNum){
    char superBlock[BLOCKSIZE];
    char block[BLOCKSIZE];
    //reading superblock
    if(readBlock(curMounted, 0, superBlock) < 0){
        return ERR_DISK_READ;
    }
    //make new free block point to beginning of free list and set superblock free list to this block
    formatBlock(block, FREE_BLOCK, superBlock[4]);
    if(writeBlock(curMounted, blockNum, block) < 0){
        return ERR_DISK_WRITE;
    }

    superBlock[4] = blockNum;
    if(writeBlock(curMounted, 0, superBlock) < 0){
        return ERR_DISK_WRITE;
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
            return ERR_DISK_READ;
        }
        nextBlock = block[2]; //linked list/ptr field, temp before free
        //actually free the block
        if(freeBlock(curBlock) < 0){
            return ERR_DISK_WRITE;
        }
        curBlock = nextBlock;
    }

    return 0;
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
        return ERR_DISK_OPEN; //open disk error
    }

    //format superblock at block 0, make sure all blocks follow format from desc
    formatBlock(block, SUPERBLOCK, 0); //don't have inode yet so 0 for now?
    block[4] = 1; //points to first free block (block 1)
    if(writeBlock(diskNum, 0, block) < 0){ //write superblock to disk
        closeDisk(diskNum);
        return ERR_DISK_WRITE;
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
            return ERR_DISK_WRITE;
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
        return ERR_TOO_MANY_FS_MOUNTED;
    }
    //fs already exists in disk so nBytes = 0
    if((curMounted = openDisk(diskname, 0)) < 0){
        curMounted = -1;
        return ERR_TOO_MANY_FS_MOUNTED;
    }
    //reading suberblock
    if((readBlock(curMounted, 0, block)) < 0){
        closeDisk(curMounted);
        curMounted = -1;
        return ERR_DISK_READ;
    }

    //verify correct file system block type, and formatting w/magic num
    if(block[0] != SUPERBLOCK || block[1] != MAGIC_NUMBER){
        closeDisk(curMounted);
        curMounted = -1;
        return ERR_BAD_FORMAT;
    }

    return 0;
}

//self explanatory
int tfs_unmount(void){
    //nothing to unmount?
    if(curMounted == -1){
        return ERR_NO_FS_MOUNTED;
    }

    if(closeDisk(curMounted) < 0){
        return ERR_DISK_CLOSE;
    }
    //free resourcetable
    while(resTable != NULL){
        DynamicResourceTable *temp = resTable;
        resTable = resTable->next;
        free(temp);
    }
    curMounted = -1;
    nextFd = 0;
    return 0;
}
 
/* Creates or Opens a file for reading and writing on the currently mounted file 
system. Creates a dynamic resource table entry for the file, and returns a file 
descriptor (integer) that can be used to reference this entry while the filesystem 
is mounted. */ 
fileDescriptor tfs_openFile(char *name){
    char block[BLOCKSIZE]; //block buff
    char inodeBuff[BLOCKSIZE];
    int newInode;
    DynamicResourceTable *newEntry;

    //check if have mounted disk
    if(curMounted == -1){
        return ERR_NO_FS_MOUNTED;
    }

    if(name == NULL){
        return ERR_BAD_FILENAME;
    }
    //check if file name <= 10 alphanumeric char
    int nameLen = strlen(name);
    if(nameLen < 1 || nameLen > 10){ //check if no name too
        return ERR_BAD_FILENAME;
    }
    //check each char is alphamumerical
    for(int i = 0; i < nameLen; i++){
        if(!isalnum(name[i])){
            return ERR_BAD_FILENAME;
        }
    }

    //next get inode metadata
    if(readBlock(curMounted, 0, block) < 0){
        return ERR_DISK_READ;
    }
    int inodeBlockNum = block[2]; //byte 2 of superblock holds inode
    //iterate through inode linke list
    while(inodeBlockNum != 0){
        if(readBlock(curMounted, inodeBlockNum, inodeBuff) < 0){
            return ERR_DISK_READ;
        }
        if(strcmp(&inodeBuff[7], name) == 0){ //name at byte 7
            break;
        }

        inodeBlockNum = inodeBuff[2]; //get next inode
    }
    //no existing inode
    if(inodeBlockNum == 0){
        newInode = findFreeBlock();
        if(newInode < 0){ //no free blocks left
            return newInode; //holds error
        }
        //new inode block points to first inode in linked list
        formatBlock(inodeBuff, INODE_BLOCK, block[2]);

        inodeBuff[4] = 0;
        inodeBuff[5] = 0; //format for inode, top file byte
        inodeBuff[6] = 0; //low file byte
        //copy name to inode bock
        strcpy(&inodeBuff[7], name);
        if(writeBlock(curMounted, newInode, inodeBuff) < 0){
            return ERR_DISK_WRITE;
        }
        //reading updated superblock into block buffer b/c was getting weird outputs w/ old inode values
        if(readBlock(curMounted, 0, block) <0){
            return ERR_DISK_READ;
        }
        //update superblock as well, new inode is first in list
        block[2] = newInode;
        if(writeBlock(curMounted, 0, block) < 0){
            return ERR_DISK_WRITE;
        }
        inodeBlockNum = newInode;
    }
    //make resource table entry
    newEntry = malloc(sizeof(DynamicResourceTable));
    if(newEntry == NULL){
        return ERR_NO_MEMORY;
    }
    newEntry->id = nextFd;
    newEntry->inodeBlock = inodeBlockNum;
    newEntry->fp = 0;
    newEntry->next = resTable;
    resTable = newEntry; //point to new entry begginning
    nextFd++;
    
    return newEntry->id;
}
 
/* Closes the file, de-allocates all system resources, and removes table entry */ 
int tfs_closeFile(fileDescriptor FD){
    DynamicResourceTable*cur = resTable;
    DynamicResourceTable *prev = NULL;
    //traverse resource table and get rid of file fd entry
    while(cur != NULL){
        if(cur->id == FD){
            if(prev == NULL){
                resTable = cur->next;
            } else {
            prev->next = cur->next;
            }

            free(cur);
            return 0;
        }
        prev = cur;
        cur = cur->next;
    }

    return ERR_FILE_NOT_OPEN;
}
 
/* Writes buffer ‘buffer’ of size ‘size’, which represents an entire file’s content, 
to the file system. Previous content (if any) will be completely lost. Sets the file 
pointer to 0 (the start of file) when done. Returns success/error codes. */ 
int tfs_writeFile(fileDescriptor FD, char *buffer, int size){
    DynamicResourceTable *file;
    char inodeBlock[BLOCKSIZE];
    char block[BLOCKSIZE];
    int firstDataBlock;
    int lastDataBlock = 0;
    int curDataBlock;
    int bytesWrote = 0;
    int bytesCopy;

    if(curMounted == -1 || size < 0){
        return ERR_NO_FS_MOUNTED;
    }
    //no buff
    if(size > 0 && buffer == NULL){
        return ERR_BAD_BUFFER;
    }
    //find resource table entry for FD
    file = findTableEntry(FD);
    if(file == NULL){
        return ERR_FILE_NOT_OPEN;
    }

    //read inode, for old data block info
    if(readBlock(curMounted, file->inodeBlock, inodeBlock) < 0){
        return ERR_DISK_READ;
    }

    firstDataBlock = (unsigned char)inodeBlock[4];
    //free resource table before writing again
    if(freeBlocks(firstDataBlock) < 0){
        return ERR_DISK_WRITE;
    }

    //reset everything
    firstDataBlock = 0;
    inodeBlock[4] = 0;
    inodeBlock[FILE_SIZE_HIGHRANGE] = 0;
    inodeBlock[FILE_SIZE_LOWRANGE] = 0;
    //write back reset changes
    if(writeBlock(curMounted, file->inodeBlock, inodeBlock) < 0){
        return ERR_DISK_WRITE;
    }
    //data block hsd 256-4 (metadata) bytes to use, so 252 bytse
    //making and allocating blocks until write whole thing into fs
    while(bytesWrote < size){
        //find free block for next section of file
        curDataBlock = findFreeBlock();
        if(curDataBlock < 0){
            return curDataBlock; //disk is full
        }
        //just changing from free to data
        formatBlock(block, DATA_BLOCK, 0);

        //how many buffer bytes fit in the data block
        bytesCopy = size - bytesWrote;
        //256-4 (where data starts), how many bytes to copy
        if(bytesCopy > (BLOCKSIZE - 4)){
            bytesCopy = (BLOCKSIZE - 4); //copy full thing
        }

        //copy section of buff into bytes 4 through 255
        memcpy(&block[4], &buffer[bytesWrote], bytesCopy);

        //write filled data block to disk
        if(writeBlock(curMounted, curDataBlock, block) < 0){
            return ERR_DISK_WRITE;
        }

        //saved b/c inode needs to point to start of linked list
        if(firstDataBlock == 0){
            firstDataBlock = curDataBlock;
        }

        //link blocks together if not end of list
        if(lastDataBlock != 0){
            if(readBlock(curMounted, lastDataBlock, block) < 0){
                return ERR_DISK_READ;
            }

            block[2] = curDataBlock;

            if(writeBlock(curMounted, lastDataBlock, block) < 0){
                return ERR_DISK_WRITE;
            }
        }

        lastDataBlock = curDataBlock;
        bytesWrote += bytesCopy; //last iteration have to add
    }

    if(readBlock(curMounted, file->inodeBlock, inodeBlock) < 0){
        return ERR_DISK_READ;
    }
    //updating inode info and writing back
    inodeBlock[4] = firstDataBlock;
    inodeBlock[FILE_SIZE_HIGHRANGE] = size / 256;
    inodeBlock[FILE_SIZE_LOWRANGE] = size % 256;
    if(writeBlock(curMounted, file->inodeBlock, inodeBlock) < 0){
        return ERR_DISK_WRITE;
    }

    //fp reset after write, so can read later
    file->fp = 0;

    return 0;
}
 
/* deletes a file and marks its blocks as free on disk. */ 
int tfs_deleteFile(fileDescriptor FD){
    DynamicResourceTable *file;
    char superBlock[BLOCKSIZE];
    char inodeBlock[BLOCKSIZE];
    char prevInode[BLOCKSIZE];
    int curInode;
    int prevInodeNum = 0;
    int nextInode;
    int firstDataBlock;

    if(curMounted == -1){
        return ERR_NO_FS_MOUNTED;
    }
    //clean up resource table
    file = findTableEntry(FD);
    if(file == NULL){
        return ERR_FILE_NOT_OPEN;
    }
    //grab current inode info
    if(readBlock(curMounted, 0, superBlock) < 0){
        return ERR_DISK_READ;
    }
    curInode = (unsigned char)superBlock[2]; //block where inode linked list starts

    //find inode in linked list
    while(curInode != 0){
        if(readBlock(curMounted, curInode, inodeBlock) < 0){
            return ERR_DISK_READ;
        }
        if(curInode == file->inodeBlock){
            break;
        }

        prevInodeNum = curInode;
        curInode = (unsigned char)inodeBlock[2];
    }
    //no inod
    if(curInode == 0){
        return ERR_INODE_NOT_FOUND;
    }
    //grab next in linked list, so can delete and set prev next to next
    nextInode = (unsigned char)inodeBlock[2];
    firstDataBlock = (unsigned char)inodeBlock[4];

    //remove inode from inode linked list
    if(prevInodeNum == 0){
        superBlock[2] = nextInode;
        if(writeBlock(curMounted, 0, superBlock) < 0){
            return ERR_DISK_WRITE;
        }
    } else {
        if(readBlock(curMounted, prevInodeNum, prevInode) < 0){
            return ERR_DISK_READ;
        }
        //set to skip over current deleting entry
        prevInode[2] = nextInode;
        if(writeBlock(curMounted, prevInodeNum, prevInode) < 0){
            return ERR_DISK_WRITE;
        }
    }

    //free every data block, then inode block
    if(freeBlocks(firstDataBlock) < 0){
        return ERR_DISK_WRITE;
    }
    if(freeBlock(curInode) < 0){
        return ERR_DISK_WRITE;
    }

    return tfs_closeFile(FD);
}
 
/* reads one byte from the file and copies it to buffer, using the current file 
pointer location and incrementing it by one upon success. If the file pointer is 
already past the end of the file then tfs_readByte() should return an error and not
 increment the file pointer. */ 
int tfs_readByte(fileDescriptor FD, char *buffer){
    DynamicResourceTable *file;
    char inode[BLOCKSIZE];
    char dataBlock[BLOCKSIZE];
    int fileSize;
    int blockOffset;
    int byteOffset;
    int currentDataBlock;
    int i;

    if(curMounted == -1){
        return ERR_NO_FS_MOUNTED;
    } 
    if(buffer == NULL){
        return ERR_BAD_BUFFER;
    }

    //get fd, inode info
    file = findTableEntry(FD);
    if(file == NULL){
        return ERR_FILE_NOT_OPEN;
    }

    //inode has first data block and total file size
    if(readBlock(curMounted, file->inodeBlock, inode) < 0){
        return ERR_DISK_READ;
    }

    //size fields from inode format
    fileSize = ((unsigned char)inode[FILE_SIZE_HIGHRANGE] * 256);
    fileSize += (unsigned char)inode[FILE_SIZE_LOWRANGE];

    //can't read past end
    if(file->fp >= fileSize){
        return ERR_EOF;
    }

    //find byte offset to read at
    blockOffset = file->fp / (BLOCKSIZE - 4);
    byteOffset = file->fp % (BLOCKSIZE - 4);

    //inode points to first data block in linked list
    currentDataBlock = (unsigned char)inode[4];

    //traverse through data block linkde list, to find wanted block
    for(i = 0; i < blockOffset; i++){
        if(currentDataBlock == 0){
            return ERR_INODE_NOT_FOUND;
        }
        if(readBlock(curMounted, currentDataBlock, dataBlock) < 0){
            return ERR_DISK_READ;
        }
        //next
        currentDataBlock = (unsigned char)dataBlock[2];
    }

    if(currentDataBlock == 0){
        return ERR_NO_MEMORY;
    }

    //read target block then get wanted data byte
    if(readBlock(curMounted, currentDataBlock, dataBlock) < 0){
        return ERR_DISK_READ;
    }

    //file start at 4 + offset = byte to read
    *buffer = dataBlock[4 + byteOffset];
    //increment ptr after successful read
    file->fp++;

    return 0;
} 
 
/* change the file pointer location to offset (absolute). Returns success/error codes.*/ 
int tfs_seek(fileDescriptor FD, int offset){
    DynamicResourceTable *file;
    char inodeBlock[BLOCKSIZE];
    int fileSize;
    //no cur mount, or no offset
    if(curMounted == -1 || offset < 0){
        return ERR_NO_FS_MOUNTED;
    }
    //get fd, inode info from resource table
    file = findTableEntry(FD);
    if(file == NULL){
        return ERR_FILE_NOT_OPEN;
    }

    if(readBlock(curMounted, file->inodeBlock, inodeBlock) < 0){
        return ERR_DISK_READ;
    }

    //get file size from metadata, get offsets, need unsigned so no error
    int highByte = (unsigned char)inodeBlock[5]; //msb and lsb holding this, from formatting deicions
    int lowByte = (unsigned char)inodeBlock[6];
    fileSize = (highByte * 256) + lowByte; //b/c offset

    if(offset > fileSize){
        return ERR_BAD_SEEK;
    }

    file->fp = offset;

    return 0;
}
 