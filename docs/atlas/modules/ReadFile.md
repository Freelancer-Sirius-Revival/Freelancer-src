---
module: ReadFile
subjects: [data-files-and-archetypes]
---
ReadFile supports plain files, UTF archives (the `.cmp`, `.3db`, `.vms`, `.txm` and other resource files), memory buffers and search paths, all behind one [[IFileSystem]] interface.

## Entry points
- [[IFileSystem]]: common interface for all file systems.
- [[CUTFFileSystem]]: file access inside UTF archives.
- [[CDosFileSystem]]: file access in local directories.
