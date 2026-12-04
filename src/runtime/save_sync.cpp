// Save sync with a recomp-saves server (save_sync.h).
#include "save_sync.h"

#include "card_image.h"
#include "discord.h"
#include "http.h"
#include "mods.h"
#include "recomp_saves_client.h"
#include "runtime.h"
#include "update.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace rt::savesync {
namespace {
namespace fs = std::filesystem;
namespace rs = recomp_saves;
using namespace std::chrono;

constexpr const char* kGame = "red_two";
constexpr const char* kSet = "saves";
constexpr const char* kCardName = "GSWE64_A.raw";  // the card's name in the bundle
constexpr milliseconds kQuiet{3000};      // a save is finished once its card writes stop this long
constexpr seconds kRetryLauncher{15};     // an unreachable server is asked again this often in the launcher
constexpr seconds kRetryPlaying{60};      // and during play
constexpr seconds kBootWait{2};           // the game's start waits this long at most for the check
constexpr int kConnectTimeout = 3;        // seconds: a server on the home network answers at once
constexpr seconds kFinishWait{4};         // and quitting for the last upload
constexpr size_t kBackupsKept = 10;

std::mutex s_mu;  // everything here but the atomics
std::condition_variable s_cv;
bool s_on = false;
Status s_status;
rs::Server s_server;
std::string s_cardPath, s_statePath, s_backupDir;
rs::SyncState s_state;      // what this device last synced (s_statePath)
rs::Revision s_serverHead;  // a conflict's other side
// requests to the worker, and what it is doing
bool s_wantCheck = false, s_wantKeepLocal = false, s_wantUseServer = false, s_wantFinish = false;
bool s_busy = false, s_checkDone = false, s_finished = false;
steady_clock::time_point s_nextRetry{};
unsigned s_seenSeq = 0;  // the card write count the last read of the card saw (worker)

std::atomic<unsigned> s_writeSeq{0};    // odd while the game writes the card's file
std::atomic<int64_t> s_lastWriteMs{0};  // when it last did
std::atomic<int> s_noteLevel{-1};       // the last mission seen during a card write (the upload's note)

int64_t nowMs() { return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(); }

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path u8path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string kb(size_t bytes) {
    char buf[32];
    snprintf(buf, sizeof buf, "%.0f KB", double(bytes) / 1024.0);
    return buf;
}

rs::HttpResponse fetch(const rs::HttpRequest& r) {
    http::Request req;
    req.url = r.url;
    req.post = r.body;
    if (!r.body.empty()) req.contentType = "application/zip";
    req.headers = r.headers;
    req.userAgent = std::string("RedTwo/") + update::version();
    req.connectTimeoutSeconds = kConnectTimeout;
    const http::Response res = http::fetch(req);
    return {res.ok, res.status, res.body};
}

// --- the local card -----------------------------------------------------------------------
struct Local {
    bool read = false;  // false: no card file yet
    std::string bundle;
    std::string sha;  // "" when the card holds no save (new, formatted) or cannot be read: nothing to keep
    std::string when;  // its newest file's time, as the game wrote it (the console's clock is the PC's)
    unsigned seq = 0;
};

Local readLocal() {
    Local l;
    std::string data;
    for (int attempt = 0; attempt < 40 && !l.read; attempt++) {  // (while the game is not writing it)
        const unsigned before = s_writeSeq.load();
        if (!(before & 1)) {
            if (!rs::readFile(s_cardPath, data)) return l;
            if (s_writeSeq.load() == before) {
                l.read = true;
                l.seq = before;
                break;
            }
        }
        std::this_thread::sleep_for(milliseconds(50));
    }
    if (!l.read) return l;
    l.bundle = rs::makeBundle({{kCardName, data}});
    std::vector<std::vector<uint8_t>> gcis;
    std::string err;
    if (card::listFiles(std::vector<uint8_t>(data.begin(), data.end()), gcis, err) && !gcis.empty()) {
        l.sha = rs::sha256Hex(l.bundle);
        uint32_t newest = 0;
        for (const auto& g : gcis) newest = std::max(newest, card::info(g.data()).modTime);
        const time_t t = time_t(946684800) + time_t(newest);  // seconds since 2000-01-01, local wall time
        struct tm tm = {};
#ifdef _WIN32
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        char buf[32];
        strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
        l.when = buf;
    }
    return l;
}

// Puts the server's card in place of the local one (a copy of which goes to sync-backups/ first).
// Before boot only: the check under the lock keeps it from racing beforeBoot().
bool installCard(const std::string& bundle, std::string& err) {
    std::vector<rs::BundleFile> files;
    if (!rs::readBundle(bundle, files, err)) return false;
    const auto it = std::find_if(files.begin(), files.end(), [](const rs::BundleFile& f) { return f.name == kCardName; });
    if (it == files.end()) {
        err = "the server's save has no memory card in it";
        return false;
    }
    const std::vector<uint8_t> img(it->data.begin(), it->data.end());
    if (img.size() < 0x80000 || img.size() > 0x1000000 || img.size() % card::kBlockSize || !card::isFormatted(img)) {
        err = "the server's memory card is not a card image";
        return false;
    }
    std::error_code ec;
    fs::create_directories(u8path(s_cardPath).parent_path(), ec);
    if (fs::exists(u8path(s_cardPath), ec)) {
        fs::create_directories(u8path(s_backupDir), ec);
        const time_t now = time(nullptr);
        struct tm tm = {};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char name[64];
        strftime(name, sizeof name, "GSWE64_A-%Y%m%d-%H%M%S.raw", &tm);
        fs::copy_file(u8path(s_cardPath), u8path(s_backupDir) / name, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            err = "could not back up this device's card (" + ec.message() + ")";
            return false;
        }
        std::vector<fs::path> backups;
        for (const auto& e : fs::directory_iterator(u8path(s_backupDir), ec))
            if (e.path().extension() == ".raw") backups.push_back(e.path());
        std::sort(backups.begin(), backups.end());  // (the names sort by time)
        for (size_t i = 0; i + kBackupsKept < backups.size(); i++) fs::remove(backups[i], ec);
        logf("sync", "this device's card backed up as %s", utf8(u8path(s_backupDir) / name).c_str());
    }
    std::lock_guard lk(s_mu);
    if (s_status.booted) {
        err = "the game has already started";
        return false;
    }
    if (!rs::writeFileAtomic(s_cardPath, it->data)) {
        err = "could not write " + s_cardPath;
        return false;
    }
    return true;
}

// --- results ------------------------------------------------------------------------------
void setStatus(Phase p, const std::string& text) {
    std::lock_guard lk(s_mu);
    s_status.phase = p;
    s_status.text = text;
}

void synced(const rs::Revision& head, const std::string& text) {
    std::lock_guard lk(s_mu);
    s_state = {head.rev, head.sha256};
    if (!rs::saveState(s_statePath, s_state)) logf("sync", "could not write %s", s_statePath.c_str());
    s_status.phase = Phase::Synced;
    s_status.text = text;
}

std::string from(const rs::Revision& r) {
    return "revision " + std::to_string(r.rev) + ", from " + (r.device.empty() ? "?" : r.device) + " at " +
           rs::localTime(r.uploaded) + (r.note.empty() ? "" : ", " + r.note);
}

void conflict(const rs::Revision& head, const Local& l) {
    logf("sync", "conflict: the server's card (%s) and this device's (saved %s) both changed since revision %d",
         from(head).c_str(), l.when.c_str(), s_state.rev);
    std::lock_guard lk(s_mu);
    s_serverHead = head;
    s_status.phase = Phase::Conflict;
    s_status.text = (head.device.empty() ? std::string("Another device") : head.device) +
                    " and this device both changed the save since they last synced.";
    s_status.localWhen = l.when;
    s_status.serverDevice = head.device;
    s_status.serverWhen = rs::localTime(head.uploaded);
    s_status.serverNote = head.note;
    s_status.serverRev = head.rev;
}

void failed(rs::Status st, const std::string& err, const char* doing) {
    logf("sync", "%s: %s (%s)", doing, rs::statusName(st), err.c_str());
    if (st == rs::Status::Offline) {
        {
            std::lock_guard lk(s_mu);
            s_nextRetry = steady_clock::now() + (s_status.booted ? kRetryPlaying : kRetryLauncher);
        }
        setStatus(Phase::Offline, "The save server is not reachable: this device's save is used, and goes up when "
                                  "the server is back.");
    } else {
        setStatus(Phase::Failed, "Save sync failed: " + err + ".");
    }
}

std::string note() {
    const int level = s_noteLevel.load();
    const char* name = level >= 0 ? discord::missionName(level) : "";
    return name && *name ? std::string("last mission: ") + name : std::string();
}

void upload(const Local& l, int base, bool force, const char* why) {
    setStatus(Phase::Uploading, "Uploading the save...");
    rs::Revision head;
    std::string err;
    const auto t0 = steady_clock::now();
    const rs::Status st = s_server.upload(kGame, kSet, l.bundle, base, force, note(), head, err);
    const long ms = long(duration_cast<milliseconds>(steady_clock::now() - t0).count());
    if (st == rs::Status::Created || st == rs::Status::Unchanged) {
        logf("sync", "%s: uploaded as revision %d (%s, %s, %ld ms)%s", why, head.rev, kb(l.bundle.size()).c_str(),
             rs::statusName(st), ms, force ? ", over the server's newer one" : "");
        synced(head, "Saved to the server at " + rs::localTime(rs::utcNow()) + " (revision " + std::to_string(head.rev) + ").");
    } else if (st == rs::Status::Conflict) {
        conflict(head, l);
    } else {
        failed(st, err, why);
    }
}

// --- the worker's jobs ----------------------------------------------------------------------
// Before the game starts: what the server has against what this device has
void check() {
    setStatus(Phase::Checking, "Asking the save server...");
    rs::Revision head;
    std::string err;
    const auto t0 = steady_clock::now();
    const rs::Status st = s_server.head(kGame, kSet, head, err);
    const long ms = long(duration_cast<milliseconds>(steady_clock::now() - t0).count());
    const Local l = readLocal();
    {
        std::lock_guard lk(s_mu);
        s_seenSeq = l.seq;
    }
    if (st != rs::Status::Ok && st != rs::Status::NotFound) {
        failed(st, err, "start check");
        return;
    }
    const rs::Revision* server = st == rs::Status::Ok ? &head : nullptr;
    const rs::Plan p = rs::plan(l.sha, s_state, server);
    logf("sync", "start check (%ld ms): server %s; this card %s, last synced revision %d -> %s", ms,
         server ? from(head).c_str() : "has none", !l.read ? "missing" : l.sha.empty() ? "has no save" : ("saved " + l.when).c_str(),
         s_state.rev, rs::planName(p));
    switch (p) {
    case rs::Plan::Nothing:
        setStatus(Phase::Synced, "Nothing saved yet, here or on the server.");
        break;
    case rs::Plan::InSync:
        synced(head, "Up to date with the server (" + from(head) + ").");
        break;
    case rs::Plan::Upload:
        upload(l, server ? s_state.rev : 0, false, "start check");
        break;
    case rs::Plan::Download: {
        if (status().booted) {  // (the check outlasted beforeBoot's wait)
            logf("sync", "the game started before the download: the server's card waits for the next start");
            setStatus(Phase::Synced, "The server has a newer save (" + from(head) + "): it is used from the next start.");
            break;
        }
        setStatus(Phase::Downloading, "Downloading the save from " + head.device + "...");
        std::string bundle;
        const rs::Status d = s_server.download(kGame, kSet, head, bundle, err);
        if (d != rs::Status::Ok) {
            failed(d, err, "download");
        } else if (!installCard(bundle, err)) {
            logf("sync", "the server's card was not put in place: %s", err.c_str());
            setStatus(Phase::Failed, "The server's save was not used: " + err + ".");
        } else {
            logf("sync", "downloaded the server's card (%s, %s)", from(head).c_str(), kb(bundle.size()).c_str());
            synced(head, "Using the save from the server (" + from(head) + ").");
        }
        break;
    }
    case rs::Plan::Conflict:
        conflict(head, l);
        break;
    }
}

// During play (and quitting): a card the game changed goes up
void syncPlayed(bool quitting) {
    {
        std::lock_guard lk(s_mu);
        if (s_status.phase == Phase::Conflict) return;  // the player picks first (keepLocal, or the next start)
        if (quitting && s_status.phase == Phase::Offline) {
            logf("sync", "quitting while the server is not reachable: the save goes up at the next start");
            return;
        }
    }
    const Local l = readLocal();
    {
        std::lock_guard lk(s_mu);
        if (!l.read || l.sha.empty()) return;
        if (l.sha == s_state.sha256 && s_status.phase != Phase::Offline && s_status.phase != Phase::Failed) return;
    }
    upload(l, s_state.rev, false, quitting ? "quitting" : "card written");
}

void keepLocalNow() {
    const Local l = readLocal();
    if (!l.read || l.sha.empty()) {
        setStatus(Phase::Failed, "This device's memory card has no save on it.");
        return;
    }
    int base;
    {
        std::lock_guard lk(s_mu);
        base = s_serverHead.rev > 0 ? s_serverHead.rev : s_state.rev;
        s_seenSeq = l.seq;
    }
    logf("sync", "conflict: the player kept this device's card");
    upload(l, base, true, "kept this device's card");
}

void useServerNow() {
    rs::Revision head;
    {
        std::lock_guard lk(s_mu);
        head = s_serverHead;
    }
    logf("sync", "conflict: the player chose the server's card (%s)", from(head).c_str());
    setStatus(Phase::Downloading, "Downloading the save from " + head.device + "...");
    std::string bundle, err;
    const rs::Status d = s_server.download(kGame, kSet, head, bundle, err);
    if (d != rs::Status::Ok) {
        failed(d, err, "download");
    } else if (!installCard(bundle, err)) {
        logf("sync", "the server's card was not put in place: %s", err.c_str());
        setStatus(Phase::Failed, "The server's save was not used: " + err + ".");
    } else {
        logf("sync", "downloaded the server's card (%s)", from(head).c_str());
        synced(head, "Using the save from the server (" + from(head) + ").");
    }
}

void worker() {
    std::unique_lock lk(s_mu);
    for (;;) {
        s_cv.wait_for(lk, milliseconds(500),
                      [] { return s_wantCheck || s_wantKeepLocal || s_wantUseServer || s_wantFinish; });
        void (*job)() = nullptr;
        if (s_wantCheck) {
            s_wantCheck = false;
            job = check;
        } else if (s_wantKeepLocal) {
            s_wantKeepLocal = false;
            job = keepLocalNow;
        } else if (s_wantUseServer) {
            s_wantUseServer = false;
            if (!s_status.booted) job = useServerNow;
        } else if (!s_status.booted && !s_wantFinish && s_status.phase == Phase::Offline &&
                   steady_clock::now() >= s_nextRetry) {
            job = check;  // (the launcher: the server may be back)
        } else if (s_status.booted || s_wantFinish) {
            // a finished card write, or a server that was away
            const unsigned seq = s_writeSeq.load();
            const bool written = seq != s_seenSeq && !(seq & 1);
            const bool quiet = nowMs() - s_lastWriteMs.load() >= kQuiet.count();
            const bool retry = s_status.phase == Phase::Offline && steady_clock::now() >= s_nextRetry;
            if (s_wantFinish || (written && quiet) || retry) {
                if (!(seq & 1)) s_seenSeq = seq;  // (whatever syncPlayed finds: no retry before the next write)
                if (retry) s_nextRetry = steady_clock::now() + kRetryPlaying;
                const bool quitting = s_wantFinish;
                s_busy = true;
                lk.unlock();
                syncPlayed(quitting);
                lk.lock();
                s_busy = false;
                if (quitting) {
                    s_wantFinish = false;
                    s_finished = true;
                }
                s_cv.notify_all();
                continue;
            }
        }
        if (!job) continue;
        s_busy = true;
        lk.unlock();
        job();
        lk.lock();
        s_busy = false;
        if (job == check) s_checkDone = true;
        s_cv.notify_all();
    }
}

bool automatedRun() {
    return envFlag("R2_BACKGROUND") || envFlag("R2_HEADLESS") || getenv("R2_INPUT");
}

}  // namespace

void init() {
    const std::string user = mods::userDir();
    if (user.empty()) return;
    const std::string cfgPath = user + "save_server.json";
    std::error_code ec;
    if (!fs::exists(u8path(cfgPath), ec)) return;  // (save sync is off: the menu shows nothing of it)
#ifdef __ANDROID__
    logf("sync", "save_server.json found, but save sync does not work on Android yet");
    return;
#endif
    if ((automatedRun() || getenv("R2_CARD_A") || envFlag("R2_NO_CARD")) && !envFlag("R2_SYNC_TEST")) {
        logf("sync", "off for this run (a test run or another card; R2_SYNC_TEST=1 allows it)");
        return;
    }
    rs::Config cfg;
    std::string err;
    if (!rs::loadConfig(cfgPath, cfg, err)) {
        logf("sync", "save_server.json: %s; save sync is off", err.c_str());
        std::lock_guard lk(s_mu);
        s_status.phase = Phase::Failed;
        s_status.text = "Save sync is off: save_server.json in Red Two's folder: " + err + ".";
        return;
    }
    s_cardPath = utf8(fs::absolute(u8path(cardImagePath(0)), ec).lexically_normal());
    s_statePath = s_cardPath + ".sync.json";
    s_backupDir = utf8(u8path(s_cardPath).parent_path() / "sync-backups");
    s_state = rs::loadState(s_statePath);
    s_server.config = cfg;
    s_server.http = fetch;
    s_server.portVersion = std::string("Red Two ") + update::version();
    logf("sync", "on: server %s as %s; card %s, last synced revision %d", cfg.url.c_str(),
         cfg.device.empty() ? "(unnamed device)" : cfg.device.c_str(), s_cardPath.c_str(), s_state.rev);
    {
        std::lock_guard lk(s_mu);
        s_on = true;
        s_wantCheck = true;
        s_status.phase = Phase::Checking;
        s_status.text = "Asking the save server...";
    }
    std::thread(worker).detach();
}

void beforeBoot() {
    if (s_on && !regionUsa()) {  // (it started with the USA card before the disc was known)
        logf("sync", "save sync covers the USA release's card only: off for %s", regionId());
        std::lock_guard lk(s_mu);
        s_on = false;
        s_status.phase = Phase::Failed;
        s_status.text = "Save sync covers the USA release only for now.";
        return;
    }
    std::unique_lock lk(s_mu);
    if (!s_on) return;
    const auto t0 = steady_clock::now();
    const bool done = s_cv.wait_for(lk, kBootWait, [] {
        return s_checkDone && !s_busy && !s_wantCheck && !s_wantUseServer && !s_wantKeepLocal;
    });
    s_status.booted = true;
    logf("sync", "the game boots (waited %ld ms%s): %s", long(duration_cast<milliseconds>(steady_clock::now() - t0).count()),
         done ? "" : ", the check was not done", s_status.text.c_str());
}

void cardWriteBegin() {
    s_writeSeq.fetch_add(1);
}

void cardWriteEnd() {
    s_lastWriteMs = nowMs();
    s_writeSeq.fetch_add(1);
    const int level = discord::level();
    if (level >= 0 && *discord::missionName(level)) s_noteLevel = level;
}

void finish() {
    std::unique_lock lk(s_mu);
    if (!s_on) return;
    s_finished = false;
    s_wantFinish = true;
    s_cv.notify_all();
    if (!s_cv.wait_for(lk, kFinishWait, [] { return s_finished; }))
        logf("sync", "quitting before the last upload finished: it goes up at the next start");
}

Status status() {
    std::lock_guard lk(s_mu);
    return s_status;
}

void keepLocal() {
    std::lock_guard lk(s_mu);
    if (!s_on || s_status.phase != Phase::Conflict) return;
    s_wantKeepLocal = true;
    s_cv.notify_all();
}

void useServer() {
    std::lock_guard lk(s_mu);
    if (!s_on || s_status.phase != Phase::Conflict || s_status.booted) return;
    s_wantUseServer = true;
    s_cv.notify_all();
}

}  // namespace rt::savesync
