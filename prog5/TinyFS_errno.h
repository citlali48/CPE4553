#ifndef TINYFS_ERRNO
#define TINYFS_ERRNO
/*
You must specify a set of unified error codes returned by your TinyFS 
interfaces. All error codes must be negative integers (-1 or lower), 
but it is up to you to assign specific meaning to each. Error codes 
must be informational only, and not used as status in subsequent 
conditionals. Create a file called tinyFS_errno.h and implement the 
codes as a set of statically defined macros. Take a look at man 3 errno
on the UNIX machines for examples of the types of errors you might 
catch and report.
*/

//disk errors
#define ERR_DISK_SIZE_INVALID -1
#define ERR_DISK_OPEN -2
#define ERR_DISK_CLOSE -3
#define ERR_DISK_READ -4
#define ERR_DISK_WRITE -5

//tinyfs errors
#define ERR_NO_FS_MOUNTED -6
#define ERR_TOO_MANY_FS_MOUNTED -7
#define ERR_BAD_FILENAME -8
#define ERR_FILE_NOT_OPEN -9
#define ERR_NO_MEMORY -10
#define ERR_BAD_BUFFER -11
#define ERR_INODE_NOT_FOUND -12
#define ERR_BAD_SEEK -13
#define ERR_MAKING_FS -14
#define ERR_DELETE_FILE -15
#define ERR_BAD_FORMAT -16
#define ERR_NO_FREE_BLOCKS -17
#define ERR_EOF -18

#endif