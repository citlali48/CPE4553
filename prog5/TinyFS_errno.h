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
#define ERR_DISK_OPEN -2
#define ERR_DISK_CLOSE -3
#define ERR_DISK_READ
#define ERR_DISK_WRITE

//tinyfs errors
#define ERR_NO_FS_MOUNTED
#define ERR_TOO_MANY_FS_MOUNTED
#define ERR_BAD_FILENAME
#define ERR_FILE_NOT_OPEN
#define ERR_MKFS
#define ERR_DELETE_FILE

#endif