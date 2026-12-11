---
module: ReadFile
subjects: [data-files-and-archetypes]
---
The file systems of the engine: plain files, UTF archives (the `.cmp`, `.3db`, `.vms`, `.txm` and other resource files), memory buffers and search paths, all behind one [[IFileSystem]] interface.

## Entry points
- [[IFileSystem]]: the interface every file system answers.
- [[CUTFFileSystem]]: a file system over a UTF archive.
- [[CDosFileSystem]]: a file system over a folder.
