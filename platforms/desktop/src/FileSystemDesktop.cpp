#include "FileSystemDesktop.h"
#include "util_string.h"

#include <algorithm>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
struct File
{
    FILE* stream = nullptr;
    std::string path;
    uint32_t size = 0;
    uint32_t position = 0;
    bool writable = false;
    bool lastWasWrite = false;
};

constexpr uint32_t kSectorSize = 512;
constexpr uint32_t kSectorsPerCluster = 128;
constexpr uint32_t kFirstDataSector = 1024;
constexpr uint32_t kFileSectors = 1u << 22; // 2 GB for each streamed file
constexpr size_t kMaxStreamedFiles = 512;

bool isFolderPath(const std::string& path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

bool endsWith(const std::string& name, const char* extension)
{
    size_t length = strlen(extension);
    return name.size() > length && strcasecmp(name.c_str() + name.size() - length, extension) == 0;
}

bool seekTo(File* file, uint32_t position)
{
    if (fseek(file->stream, position, SEEK_SET) != 0)
    {
        return false;
    }
    file->position = position;
    file->lastWasWrite = false;
    return true;
}
}

std::string FileSystemDesktop::resolve(const char* path) const
{
    std::string result = root;
    const char* p = path;
    while (*p)
    {
        while (*p == '/' || *p == '\\')
        {
            p++;
        }
        const char* start = p;
        while (*p && *p != '/' && *p != '\\')
        {
            p++;
        }
        std::string part(start, p - start);
        if (!part.empty() && part != "." && part != "..")
        {
            result += '/';
            result += part;
        }
    }
    return result;
}

bool FileSystemDesktop::exists(const char* path)
{
    struct stat info;
    return stat(resolve(path).c_str(), &info) == 0;
}

bool FileSystemDesktop::rename(const char* oldPath, const char* newPath)
{
    std::string from = resolve(oldPath), to = resolve(newPath);
    struct stat a, b;
    if (stat(from.c_str(), &a) != 0)
    {
        return false;
    }
    // the same file under another case is not a clash
    if (stat(to.c_str(), &b) == 0 && !(a.st_ino == b.st_ino && a.st_dev == b.st_dev))
    {
        return false;
    }
    return ::rename(from.c_str(), to.c_str()) == 0;
}

bool FileSystemDesktop::mkdir(uint8_t, const char* path, bool)
{
    std::string full = resolve(path);
    return ::mkdir(full.c_str(), 0755) == 0 || isFolderPath(full);
}

bool FileSystemDesktop::remove(const char* path)
{
    std::string full = resolve(path);
    if (full == root)
    {
        return false;
    }
    return isFolderPath(full) ? rmdir(full.c_str()) == 0 : unlink(full.c_str()) == 0;
}

bool FileSystemDesktop::removeTree(const std::string& path, bool removeFolder)
{
    DIR* dir = opendir(path.c_str());
    if (dir == nullptr)
    {
        return false;
    }
    std::vector<std::string> names;
    while (dirent* item = readdir(dir))
    {
        if (strcmp(item->d_name, ".") != 0 && strcmp(item->d_name, "..") != 0)
        {
            names.push_back(item->d_name);
        }
    }
    closedir(dir);

    for (const std::string& name : names)
    {
        std::string full = path + "/" + name;
        struct stat info;
        // lstat: a link inside the folder is removed, not followed
        if (lstat(full.c_str(), &info) != 0)
        {
            return false;
        }
        bool done = S_ISDIR(info.st_mode) ? removeTree(full, true) : unlink(full.c_str()) == 0;
        if (!done)
        {
            return false;
        }
    }
    return !removeFolder || rmdir(path.c_str()) == 0;
}

bool FileSystemDesktop::removeDirWithFiles(const char* path)
{
    std::string full = resolve(path);
    return full != root && removeTree(full, true);
}

bool FileSystemDesktop::removeOnlyDirFiles(const char* path)
{
    std::string full = resolve(path);
    return full != root && removeTree(full, false);
}

//=======================================================================
// Files
//=======================================================================
size_t FileSystemDesktop::getFileSize(const char* path)
{
    struct stat info;
    return stat(resolve(path).c_str(), &info) == 0 && S_ISREG(info.st_mode) ? info.st_size : 0;
}

size_t FileSystemDesktop::getFileSize(FileHandle fileHandle)
{
    return isFileOpen(fileHandle) ? ((File*)fileHandle)->size : 0;
}

size_t FileSystemDesktop::getFileAvailable(FileHandle fileHandle)
{
    File* file = (File*)fileHandle;
    return isFileOpen(file) && file->size > file->position ? file->size - file->position : 0;
}

std::tuple<bool, FileSystem::FileHandle> FileSystemDesktop::openFile(const char* filepath,
                                                                     FileOpenMode openMode,
                                                                     FileHandle* fileHandle)
{
    File* file = fileHandle && *fileHandle ? (File*)*fileHandle : new File;
    if (fileHandle)
    {
        *fileHandle = file;
    }
    if (file->stream)
    {
        fclose(file->stream);
    }
    *file = File();

    file->path = resolve(filepath);
    if (!isFolderPath(file->path))
    {
        const char* path = file->path.c_str();
        switch (openMode)
        {
            case kWriteCreateNew: file->stream = fopen(path, "w+b"); break;
            case kWriteOpen:
            case kWriteAppend:
                file->stream = fopen(path, "r+b");
                if (file->stream == nullptr)
                {
                    file->stream = fopen(path, "w+b");
                }
                break;
            default: file->stream = fopen(path, "rb"); break;
        }
    }

    if (file->stream == nullptr)
    {
        if (fileHandle == nullptr)
        {
            delete file;
            file = nullptr;
        }
        return { false, file };
    }

    file->writable = openMode != kRead;
    fseek(file->stream, 0, SEEK_END);
    file->size = ftell(file->stream);
    seekTo(file, openMode == kWriteAppend ? file->size : 0);
    return { true, file };
}

size_t FileSystemDesktop::readFile(void* destBuf, size_t bufLen, FileHandle fileHandle)
{
    File* file = (File*)fileHandle;
    if (!isFileOpen(file))
    {
        return 0;
    }
    if (file->lastWasWrite)
    {
        seekTo(file, file->position);
    }
    size_t read = fread(destBuf, 1, bufLen, file->stream);
    file->position += read;
    return read;
}

size_t FileSystemDesktop::writeFile(const void* data, size_t dataSize, FileHandle fileHandle)
{
    File* file = (File*)fileHandle;
    if (!isFileOpen(file) || !file->writable)
    {
        return 0;
    }
    if (!file->lastWasWrite)
    {
        seekTo(file, file->position);
        file->lastWasWrite = true;
    }
    size_t written = fwrite(data, 1, dataSize, file->stream);
    file->position += written;
    file->size = std::max(file->size, file->position);
    return written;
}

bool FileSystemDesktop::seekFileCur(int offset, FileHandle fileHandle)
{
    File* file = (File*)fileHandle;
    return isFileOpen(file) && seekFile((uint32_t)(file->position + offset), fileHandle);
}

bool FileSystemDesktop::seekFile(uint32_t pos, FileHandle fileHandle)
{
    File* file = (File*)fileHandle;
    if (!isFileOpen(file))
    {
        return false;
    }
    if (!file->writable && pos > file->size)
    {
        pos = file->size; // as FatFs does
    }
    return seekTo(file, pos);
}

void FileSystemDesktop::closeFile(FileHandle fileHandle, bool deleteOnClose)
{
    File* file = (File*)fileHandle;
    if (file == nullptr)
    {
        return;
    }
    if (file->stream)
    {
        fclose(file->stream);
        file->stream = nullptr;
    }
    if (deleteOnClose)
    {
        delete file;
    }
}

void FileSystemDesktop::endFile(FileHandle fileHandle) // cuts the file at the current position
{
    File* file = (File*)fileHandle;
    if (isFileOpen(file) && file->writable)
    {
        fflush(file->stream);
        if (ftruncate(fileno(file->stream), file->position) == 0)
        {
            file->size = file->position;
        }
        seekTo(file, file->position);
    }
}

bool FileSystemDesktop::isFileOpen(FileHandle fileHandle)
{
    return fileHandle != nullptr && ((File*)fileHandle)->stream != nullptr;
}

//=======================================================================
// Sample streaming
//=======================================================================
bool FileSystemDesktop::enableFastSeek(FileHandle fileHandle,
                                       uint32_t* clmtBuffer,
                                       uint32_t clmtElementCount,
                                       uint32_t* outDatabaseSector,
                                       uint32_t* outSectorsPerCluster)
{
    File* file = (File*)fileHandle;
    if (!isFileOpen(file) || clmtBuffer == nullptr || clmtElementCount < 4)
    {
        return false;
    }

    size_t index =
      std::find(streamedFiles.begin(), streamedFiles.end(), file->path) - streamedFiles.begin();
    if (index == streamedFiles.size())
    {
        if (streamedFiles.size() < kMaxStreamedFiles)
        {
            streamedFiles.push_back(file->path);
        }
        else // reuse the oldest: far more than the 48 instruments can use at once
        {
            index = nextStreamedFile;
            nextStreamedFile = (nextStreamedFile + 1) % kMaxStreamedFiles;
            streamedFiles[index] = file->path;
        }
    }

    // one run of clusters: size of the table, length, first cluster, end
    clmtBuffer[0] = 4;
    clmtBuffer[1] = kFileSectors / kSectorsPerCluster;
    clmtBuffer[2] = 2 + index * (kFileSectors / kSectorsPerCluster);
    clmtBuffer[3] = 0;
    if (outDatabaseSector)
    {
        *outDatabaseSector = kFirstDataSector;
    }
    if (outSectorsPerCluster)
    {
        *outSectorsPerCluster = kSectorsPerCluster;
    }
    return true;
}

bool FileSystemDesktop::readSectorsAsync(uint8_t* buffer, uint32_t startSector, uint32_t sectorCount)
{
    uint32_t sector = startSector - kFirstDataSector;
    size_t index = sector / kFileSectors;
    asyncDone = true;
    asyncSuccess = false;
    if (startSector < kFirstDataSector || index >= streamedFiles.size())
    {
        return false;
    }

    FILE* stream = fopen(streamedFiles[index].c_str(), "rb");
    if (stream == nullptr)
    {
        return false;
    }
    size_t size = sectorCount * kSectorSize, read = 0;
    if (fseek(stream, (sector % kFileSectors) * kSectorSize, SEEK_SET) == 0)
    {
        read = fread(buffer, 1, size, stream);
    }
    fclose(stream);
    memset(buffer + read, 0, size - read);
    asyncSuccess = true;
    return true;
}

bool FileSystemDesktop::pollAsyncRead(bool* outSuccess)
{
    if (outSuccess)
    {
        *outSuccess = asyncSuccess;
    }
    return asyncDone;
}

//=======================================================================
// Folders
//=======================================================================
bool FileSystemDesktop::readFolder(const char* path,
                                   std::vector<Entry>& entries,
                                   bool withHidden) const
{
    std::string full = resolve(path);
    DIR* dir = opendir(full.c_str());
    if (dir == nullptr)
    {
        return false;
    }
    while (dirent* item = readdir(dir))
    {
        if (item->d_name[0] == '.' && (!withHidden || !strcmp(item->d_name, ".") ||
                                       !strcmp(item->d_name, "..")))
        {
            continue;
        }
        struct stat info;
        if (stat((full + "/" + item->d_name).c_str(), &info) == 0)
        {
            entries.push_back({ item->d_name, S_ISDIR(info.st_mode) != 0, (uint32_t)info.st_size });
        }
    }
    closedir(dir);

    std::sort(entries.begin(),
              entries.end(),
              [](const Entry& a, const Entry& b)
              {
                  // compareStrings also says true for equal names
                  bool less = compareStrings(a.name.c_str(), b.name.c_str());
                  bool more = compareStrings(b.name.c_str(), a.name.c_str());
                  return less != more ? less : a.name < b.name;
              });
    return true;
}

bool FileSystemDesktop::matches(const Entry& entry, enListFileFilter filter, size_t folderPathLength)
{
    if (filter == enListFileFilter_all)
    {
        return true;
    }
    if (entry.isFolder != (filter == enListFileFilter_folder))
    {
        return false;
    }
    const std::string& name = entry.name;
    switch (filter)
    {
        case enListFileFilter_folder: return name != "__MACOSX";
        case enListFileFilter_wave:
        case enListFileFilter_wave_inst:
            return folderPathLength + name.size() <= 253 &&
                   (endsWith(name, ".wav") ||
                    (filter == enListFileFilter_wave_inst && endsWith(name, ".pti")));
        case enListFileFilter_firmware:
            return name.compare(0, 11, "TrackerPlus") == 0 && endsWith(name, ".ptf");
        case enListFileFilter_mod: return endsWith(name, ".mod") || endsWith(name, ".it");
        case enListFileFilter_game: return endsWith(name, ".nes");
        default: return false;
    }
}

int FileSystemDesktop::createInstrumentsList(const char* path,
                                             char** list,
                                             uint8_t list_length,
                                             uint32_t* sizeOut)
{
    std::vector<Entry> entries;
    if (!readFolder(path, entries))
    {
        return kListError;
    }

    // "12 Name.pti" goes to slot 12
    int found = 0;
    for (const Entry& entry : entries)
    {
        const char* name = entry.name.c_str();
        if (found >= list_length || entry.isFolder || !endsWith(entry.name, ".pti") ||
            !isdigit((uint8_t)name[0]))
        {
            continue;
        }
        int number = name[0] - '0';
        const char* p = name + 1;
        if (isdigit((uint8_t)*p))
        {
            number = number * 10 + *p++ - '0';
        }
        if (*p++ != ' ' || number < 1 || number > 48 || list[number - 1] != nullptr)
        {
            continue;
        }
        int length = entry.name.size() - (p - name) - 4;
        if (length < 0)
        {
            continue;
        }
        char* copy = new char[length + 1];
        memcpy(copy, p, length);
        copy[length] = 0;
        list[number - 1] = copy;
        *sizeOut += entry.size;
        found++;
    }
    return found;
}

int FileSystemDesktop::countContainedFiles(const char* path)
{
    std::vector<Entry> entries;
    readFolder(path, entries);
    return std::count_if(entries.begin(),
                         entries.end(),
                         [&](const Entry& entry) {
                             return entry.isFolder ||
                                    matches(entry, enListFileFilter_wave, strlen(path));
                         });
}

int FileSystemDesktop::createFilesList(const char* path,
                                       uint8_t start_line,
                                       char** list,
                                       uint8_t list_length,
                                       uint16_t max_used_memory,
                                       enListFileFilter filter,
                                       uint16_t skip_count,
                                       uint16_t max_files_in_subdir,
                                       enListFileFilter folderSizeFilter)
{
    std::vector<Entry> entries;
    if (!readFolder(path, entries))
    {
        return kListError;
    }

    for (int i = 0; i < list_length; i++)
    {
        delete[] list[i];
        list[i] = nullptr;
    }
    int n = start_line;
    if (max_used_memory < 255)
    {
        return n;
    }

    int used = 0;
    auto add = [&](const std::string& name)
    {
        list[n] = new char[name.size() + 1];
        strcpy(list[n], name.c_str());
        used += name.size() + 1;
        n++;
    };

    for (const Entry& entry : entries)
    {
        if (n >= list_length || used > max_used_memory - 255)
        {
            break;
        }
        if (!matches(entry, filter, strlen(path)))
        {
            continue;
        }
        if (skip_count > 0)
        {
            skip_count--;
            continue;
        }
        if (!entry.isFolder)
        {
            add(entry.name);
            continue;
        }

        std::string name = "/" + entry.name;
        int files = 0;
        if (max_files_in_subdir != 0)
        {
            std::vector<Entry> inside;
            std::string sub = std::string(path) + name;
            readFolder(sub.c_str(), inside);
            files = std::count_if(inside.begin(),
                                  inside.end(),
                                  [&](const Entry& e)
                                  { return matches(e, folderSizeFilter, sub.size()); });
        }
        if (max_files_in_subdir == 0 || files <= max_files_in_subdir)
        {
            add(name);
            continue;
        }
        // a large folder is listed in parts
        for (int offset = 0; offset < files && n < list_length; offset += max_files_in_subdir)
        {
            add(name + " (" + std::to_string(offset + 1) + "-" +
                std::to_string(offset + max_files_in_subdir) + ")");
        }
    }
    return n;
}

void FileSystemDesktop::listDirContents(const char* dirpath,
                                        DirContentType contentType,
                                        std::function<bool(const char* name)> nameFilter,
                                        char* namesBuffer,
                                        int namesBufferSize,
                                        int maxNameLen,
                                        int& count,
                                        char** fileList)
{
    std::vector<Entry> entries;
    readFolder(dirpath, entries);

    int found = 0;
    for (const Entry& entry : entries)
    {
        if (found >= count)
        {
            break;
        }
        if (entry.isFolder != (contentType == kFolders) || entry.name == "__MACOSX" ||
            (nameFilter && !nameFilter(entry.name.c_str())))
        {
            continue;
        }
        std::string name = entry.isFolder ? "/" + entry.name : entry.name;
        int size = name.size() + 1;
        if (size > namesBufferSize)
        {
            break;
        }
        if (size > maxNameLen)
        {
            continue;
        }
        memcpy(namesBuffer, name.c_str(), size);
        fileList[found++] = namesBuffer;
        namesBuffer += size;
        namesBufferSize -= size;
    }
    count = found;
}
