#include "red/save.hpp"

#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace red {
namespace fs = std::filesystem;

bool hasName(const Save& ram) {
    auto first = ram.begin() + 0x2598;
    return std::find(first, first + 11, 0x50) != first + 11;
}

Byte mainChecksum(const Save& ram) {
    Byte sum = 0;
    for (std::size_t i = 0x2598; i < 0x3523; ++i) sum += ram[i];
    return Byte(~sum);
}

bool validSave(const Save& ram) {
    return hasName(ram) && mainChecksum(ram) == ram[0x3523];
}

bool erased(const Save& ram) {
    return std::all_of(ram.begin(), ram.end(), [](Byte b) { return b == 0xff; });
}

Save readSave(const fs::path& path) {
    Save result;
    result.fill(0xff);
    if (!fs::exists(path)) return result;
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(result.data()), result.size()) ||
        in.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Cannot load this save. Expected 32,768 bytes. The file was left untouched.");
    if (!validSave(result) && !erased(result))
        throw std::runtime_error("Save validation failed. Preserve the file and restore a valid backup.");
    return result;
}

static void replaceFile(const fs::path& from, const fs::path& to) {
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(int(GetLastError()), std::system_category(), "Replacing save");
#else
    fs::rename(from, to);
#endif
}

namespace {
fs::path lockPath(fs::path file) {
    file += ".lock";
    return file;
}

fs::path backupPath(fs::path file) {
    file += ".bak";
    return file;
}

bool samePath(const fs::path& left, const fs::path& right) {
    if (fs::exists(left) && fs::exists(right) && fs::equivalent(left, right)) return true;
    const auto a = fs::weakly_canonical(fs::absolute(left));
    const auto b = fs::weakly_canonical(fs::absolute(right));
#ifdef _WIN32
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
    return a == b;
#endif
}

void verifiedFile(const fs::path& path, const Save& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    out.close();
    if (readSave(path) != bytes) throw std::runtime_error("Save verification failed.");
}

// Each participant gets a staged update in the destination directory.
// All staging and backup work can finish before either live file changes.
class Update {
    fs::path path_, temp_, backup_, staging_;
    Save prior_{};
    bool change_ = false, backupNeeded_ = false;
    bool ownsTemp_ = false, ownsStaging_ = false;

    void stageLive(const Save& bytes) {
        if (fs::exists(fs::symlink_status(temp_)))
            throw std::runtime_error("Temporary save already exists.");
        ownsTemp_ = true;
        verifiedFile(temp_, bytes);
    }
public:
    explicit Update(const fs::path& path) : path_(path), temp_(path), backup_(backupPath(path)), staging_(backup_) {
        if (path.empty()) throw std::runtime_error("Save path is empty.");
        const auto suffix = ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        temp_ += suffix;
        staging_ += suffix;
    }
    Update(const Update&) = delete;
    Update& operator=(const Update&) = delete;

    ~Update() {
        std::error_code ec;
        if (ownsTemp_) fs::remove(temp_, ec);
        if (ownsStaging_) fs::remove(staging_, ec);
    }

    void stage(const Save& bytes) {
        if (!validSave(bytes) && !erased(bytes))
            throw std::runtime_error("Refusing to persist an incomplete save.");
        const bool exists = fs::exists(path_);
        prior_ = readSave(path_);
        if (exists && prior_ == bytes) return;
        if (path_.has_parent_path()) fs::create_directories(path_.parent_path());
        stageLive(bytes);
        backupNeeded_ = validSave(prior_);
        if (backupNeeded_) {
            fs::copy_file(path_, staging_);
            ownsStaging_ = true;
            if (readSave(staging_) != prior_) throw std::runtime_error("Backup verification failed.");
        }
        change_ = true;
    }

    void backup() {
        if (!backupNeeded_) return;
        replaceFile(staging_, backup_);
        ownsStaging_ = false;
    }

    void commit() {
        if (!change_) return;
        replaceFile(temp_, path_);
        ownsTemp_ = false;
    }

    void restore() {
        if (!change_) return;
        stageLive(prior_);
        commit();
    }
};
} // namespace

SaveLock::SaveLock(const fs::path& path) {
    if (path.empty()) throw std::runtime_error("Save path is empty.");
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    // Keep a stable companion file. The save itself is replaced by rename.
    // Removing the lock file on close could race a new session opening it.
    const auto file = lockPath(path);
    const auto status = fs::symlink_status(file);
    if (fs::exists(status) && !fs::is_regular_file(status))
        throw std::runtime_error("The save lock path is not a regular file.");
#ifdef _WIN32
    if (_wsopen_s(&file_, file.c_str(), _O_RDWR | _O_CREAT | _O_BINARY | _O_NOINHERIT,
                  _SH_DENYRW, _S_IREAD | _S_IWRITE) == 0) return;
#else
    file_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (file_ >= 0) {
        if (::flock(file_, LOCK_EX | LOCK_NB) == 0) return;
        ::close(file_);
    }
#endif
    throw std::runtime_error("Cannot lock the save. Close other game windows using it or choose a writable save folder.");
}

SaveLock::~SaveLock() {
#ifdef _WIN32
    _close(file_);
#else
    ::close(file_);
#endif
}

void validatePaths(const fs::path& left, const fs::path& right, const fs::path& screenshot) {
    auto overlaps = [](const fs::path& file, const fs::path& save) {
        return samePath(file, save) || samePath(file, backupPath(save)) || samePath(file, lockPath(save));
    };
    if (!right.empty() && (overlaps(right, left) || overlaps(backupPath(right), left) ||
                           overlaps(lockPath(right), left)))
        throw std::runtime_error("Local play requires separate saves, backups and lock paths.");
    if (!screenshot.empty() && (overlaps(screenshot, left) ||
        (!right.empty() && overlaps(screenshot, right))))
        throw std::runtime_error("Choose a screenshot path separate from saves, backups and locks.");
}

void writeSave(const fs::path& path, const Save& bytes) {
    Update update(path);
    update.stage(bytes);
    update.backup();
    update.commit();
}

void writeSavePair(const fs::path& left, const Save& first, const fs::path& right, const Save& second) {
    validatePaths(left, right, {});
    Update a(left), b(right);
    a.stage(first);
    b.stage(second);
    a.backup();
    b.backup();
    a.commit();
    // Two filesystem renames cannot be crash-atomic. If the second
    // replacement fails, attempt to restore the first and keep both backups.
    try {
        b.commit();
    } catch (...) {
        try {
            a.restore();
        } catch (...) {
            throw std::runtime_error("Could not finish saving the trade or roll back. Restore both .bak files.");
        }
        throw;
    }
}
} // namespace red
