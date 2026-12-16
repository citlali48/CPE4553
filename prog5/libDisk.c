#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "libDisk.h"
#include "tinyFS.h"
#include "TinyFS_errno.h"

/* This functions opens a regular UNIX file and designates the 
first nBytes of it as space for the emulated disk. 

- If nBytes is not exactly a multiple of BLOCKSIZE then the disk size will be 
the closest multiple of BLOCKSIZE that is lower than nByte (but 
greater than 0) 

- If nBytes is less than BLOCKSIZE failure should be returned. 

- If nBytes > BLOCKSIZE and there is already a file 
by the given filename, that file’s content may be overwritten. 

- If nBytes is 0, an existing disk is opened, and the content must 
not be overwritten in this function. 

There is no requirement to maintain integrity of any file content beyond nBytes. The return 
value is negative on failure or a disk number on success. */ 
int openDisk(char *filename, int nBytes){
    int diskFd;
    int diskSize;

    if(nBytes == 0){ //there is an existing disk
        //open disk, must not overwrite file contents here
        diskFd = open(filename, O_RDWR); //open for read and write to not overwrite
        if(diskFd == -1){
            return ERR_DISK_OPEN;//no file found tho
        }
        //also how do we allocate space? if needed
        return diskFd;
    }

    if(nBytes < BLOCKSIZE){
        return ERR_DISK_SIZE_INVALID;//replace w/failure flag from errno
    }
    
    //else if nBytes => Blocksize, meaning may overwrite exiting file contents
    diskFd = open(filename, O_CREAT | O_RDWR | O_TRUNC, 0644); //open, create, and overwrite if exists, w/all permissions
    if(diskFd == -1){
        return ERR_DISK_OPEN;//no file found tho
    }

    //if not multiple of blocksize, calculate diskSize w/floor division
    diskSize = (nBytes / BLOCKSIZE) * BLOCKSIZE;
    //diskSize <= 0 should never happen with nBytes < BLOCKSIZE check
    //after opening need to use disksize to resize disk if truncated
    if(ftruncate(diskFd, diskSize) == -1){ //resizes file to diskSize length!!
        close(diskFd);
        return ERR_DISK_OPEN;
    }
    
    return diskFd;
}

int closeDisk(int disk){
    if(close(disk) < 0){
        return ERR_DISK_CLOSE;
    }

    return 0;
}
 
/* readBlock() reads an entire block of BLOCKSIZE bytes from the 
open disk (identified by ‘disk’) and copies the result into a 
local buffer (must be at least of BLOCKSIZE bytes). The bNum is 
a logical block number, which must be translated into a byte offset 
within the disk. The translation from logical to physical block is 
straightforward: bNum=0 is the very first byte of the file. bNum=1 
is BLOCKSIZE bytes into the disk, bNum=n is n*BLOCKSIZE bytes into 
the disk. On success, it returns 0. -1 or smaller is returned if 
disk is not available (hasn’t been opened) or any other failures. 
You must define your own error code system. */ 
int readBlock(int disk, int bNum, void *block){
    int offset = bNum * BLOCKSIZE;
    ssize_t bytesRead;

    if(disk < 0 || block == NULL){ //disk open errors, or no local buffer
        return ERR_DISK_READ;
    }

    //use lseek to move to offset we want before reading
    if(lseek(disk, offset, SEEK_SET) == -1){
        return ERR_DISK_READ;
    }

    if((bytesRead = read(disk, block, BLOCKSIZE)) != BLOCKSIZE){ //didn't read full block
        return ERR_DISK_READ;
    }

    return 0;
}
 
/* writeBlock() takes disk number ‘disk’ and logical block number 
‘bNum’ and writes the content of the buffer ‘block’ to that location. 
‘block’ must be a buffer of BLOCKSIZE bytes long. Just as in readBlock(), 
writeBlock() must translate the logical block bNum to the correct 
byte position in the file. On success, it returns 0. -1 or smaller 
is returned if disk is not available (i.e. hasn’t been opened) or any 
other failures. You must define your own error code system. */ 
int writeBlock(int disk, int bNum, void *block){
    int offset = bNum * BLOCKSIZE;
    ssize_t bytesWrote;

    if(disk < 0 || block == NULL){ //disk open errors, or no local buffer
        return ERR_DISK_WRITE;
    }

    //use lseek to move to offset we want before reading
    if(lseek(disk, offset, SEEK_SET) == -1){
        return ERR_DISK_WRITE;
    }

    if((bytesWrote = write(disk, block, BLOCKSIZE)) != BLOCKSIZE){ //didn't read full block
        return ERR_DISK_WRITE;
    }

    return 0;
}