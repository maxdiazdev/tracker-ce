#ifndef DESKTOP_FILESYSTEMDESKTOP_H_
#define DESKTOP_FILESYSTEMDESKTOP_H_

#include "Platform.h"

#include <string>
#include <vector>

// The SD card as a folder on the computer. Behaves like the Tracker's FAT driver: a path never
// leaves the folder, renaming does not overwrite, hidden files are left out of the lists.
class FileSystemDesktop final : public FileSystem
{
  public:
    void init(const char* rootPath) { root = rootPath; }

    bool isSdCardInserted() override { return true; }
    void setMountEventCallback(CardStateChangeCallback) override {}

    bool exists(const char* path) override;
    bool rename(const char* oldPath, const char* newPath) override;
    bool mkdir(uint8_t hidden, const char* path, bool pFlag = true) override;
    bool remove(const char* path) override;
    bool removeDirWithFiles(const char* path) override;
    bool removeOnlyDirFiles(const char* path) override;

    size_t getFileSize(const char* path) override;
    size_t getFileSize(FileHandle fileHandle) override;
    size_t getFileAvailable(FileHandle fileHandle) override;
    std::tuple<bool, FileHandle> openFile(const char* filepath,
                                          FileOpenMode openMode = kRead,
                                          FileHandle* fileHandle = nullptr) override;
    size_t readFile(void* destBuf, size_t bufLen, FileHandle file) override;
    size_t writeFile(const void* data, size_t dataSize, FileHandle fileHandle) override;
    bool seekFileCur(int offset, FileHandle fileHandle) override;
    bool seekFile(uint32_t pos, FileHandle fileHandle) override;
    void closeFile(FileHandle file, bool deleteOnClose = true) override;
    void endFile(FileHandle file) override;
    bool isFileOpen(FileHandle file) override;

    // Sample streaming reads the card by sector number. Each streamed file gets its own range of
    // made-up sectors, and a read of those sectors reads the file.
    bool enableFastSeek(FileHandle fileHandle,
                        uint32_t* clmtBuffer,
                        uint32_t clmtElementCount,
                        uint32_t* outDatabaseSector = nullptr,
                        uint32_t* outSectorsPerCluster = nullptr) override;
    bool readSectorsAsync(uint8_t* buffer, uint32_t startSector, uint32_t sectorCount) override;
    bool pollAsyncRead(bool* outSuccess = nullptr) override;
    bool waitAsyncRead() override { return pollAsyncRead(); }
    bool isAsyncReadBusy() override { return false; }

    int createInstrumentsList(const char* path,
                              char** list,
                              uint8_t list_length,
                              uint32_t* sizeOut) override;
    int countContainedFiles(const char* path) override;
    int createFilesList(const char* path,
                        uint8_t start_line,
                        char** list,
                        uint8_t list_length,
                        uint16_t max_used_memory,
                        enListFileFilter filter = enListFileFilter_all,
                        uint16_t skip_count = 0,
                        uint16_t max_files_in_subdir = 0,
                        enListFileFilter folderSizeFilter = enListFileFilter_all) override;
    void listDirContents(const char* dirpath,
                         DirContentType contentType,
                         std::function<bool(const char* name)> nameFilter,
                         char* namesBuffer,
                         int namesBufferSize,
                         int maxNameLen,
                         int& outNamesCount,
                         char** fileList) override;

    // The games are not part of the Mac app
    int readNbFiles(const char*) override { return 0; }
    bool nesDir_open(const char*) override { return false; }
    bool nesDir_readItem(char*, uint8_t*, uint8_t*, uint32_t*) override { return false; }
    void nesDir_close() override {}

  private:
    struct Entry
    {
        std::string name;
        bool isFolder;
        uint32_t size;
    };

    std::string resolve(const char* path) const;
    bool readFolder(const char* path, std::vector<Entry>& entries, bool withHidden = false) const;
    bool removeTree(const std::string& path, bool removeFolder);
    static bool matches(const Entry& entry, enListFileFilter filter, size_t folderPathLength);

    std::string root;
    std::vector<std::string> streamedFiles;
    size_t nextStreamedFile = 0;
    bool asyncDone = false;
    bool asyncSuccess = false;
};

#endif /* DESKTOP_FILESYSTEMDESKTOP_H_ */
