// Avatars shown to other players: the messages, the sending in pieces, and the avatars kept by what is in them. Works without the game.
#include "share.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace AvatarExtender::Share {
    namespace fs = std::filesystem;

    namespace {
        /// SHA-256 as FIPS 180-4 describes it
        struct Sha256 {
            uint32_t h[8]{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
            uint8_t block[64]{};
            size_t used = 0;
            uint64_t total = 0;

            static uint32_t Turn(uint32_t x, int n) { return x >> n | x << (32 - n); }
            void Block(uint8_t const* p) {
                static constexpr uint32_t k[64]{
                    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
                    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
                    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
                    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
                uint32_t w[64];
                for (int i = 0; i < 16; i++) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
                for (int i = 16; i < 64; i++) {
                    uint32_t const s0 = Turn(w[i - 15], 7) ^ Turn(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = Turn(w[i - 2], 17) ^ Turn(w[i - 2], 19) ^ (w[i - 2] >> 10);
                    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
                }
                uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], j = h[7];
                for (int i = 0; i < 64; i++) {
                    uint32_t const t1 = j + (Turn(e, 6) ^ Turn(e, 11) ^ Turn(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
                    uint32_t const t2 = (Turn(a, 2) ^ Turn(a, 13) ^ Turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
                    j = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
                }
                h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += j;
            }
            void Add(uint8_t const* p, size_t n) {
                total += n;
                while (n) {
                    size_t const take = std::min(n, 64 - used);
                    std::memcpy(block + used, p, take);
                    used += take; p += take; n -= take;
                    if (used == 64) { Block(block); used = 0; }
                }
            }
            Hash End() {
                uint64_t const bits = total * 8;
                uint8_t const one = 0x80, zero = 0;
                Add(&one, 1);
                while (used != 56) Add(&zero, 1);
                uint8_t length[8];
                for (int i = 0; i < 8; i++) length[i] = uint8_t(bits >> (56 - 8 * i));
                Add(length, 8);
                Hash out;
                for (int i = 0; i < 8; i++) for (int k = 0; k < 4; k++) out[size_t(4 * i + k)] = uint8_t(h[i] >> (24 - 8 * k));
                return out;
            }
        };

        constexpr uint8_t MAGIC[2]{'A', 'X'}, FORMAT = 1;
        constexpr size_t NAME = 200;

        bool IsAvatar(fs::path const& file) {
            std::string ext = file.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
            return ext == ".avatar" || ext == ".qavatar";
        }
        int64_t TimeOf(fs::path const& file) {
            std::error_code error;
            auto const time = fs::last_write_time(file, error);
            return error ? 0 : int64_t(time.time_since_epoch().count());
        }
    }

    Hash HashOf(std::span<uint8_t const> bytes) { Sha256 sha; sha.Add(bytes.data(), bytes.size()); return sha.End(); }
    Hash HashOf(fs::path const& file) {
        std::ifstream in(file, std::ios::binary);
        if (!in) throw std::runtime_error("can't be read: " + file.filename().string());
        Sha256 sha;
        std::vector<char> buffer(1 << 16);
        while (in) {
            in.read(buffer.data(), std::streamsize(buffer.size()));
            sha.Add(reinterpret_cast<uint8_t const*>(buffer.data()), size_t(in.gcount()));
        }
        if (in.bad()) throw std::runtime_error("can't be read: " + file.filename().string());
        return sha.End();
    }
    std::string Hex(Hash const& hash) {
        static constexpr char digits[] = "0123456789abcdef";
        std::string out;
        for (auto b : hash) { out += digits[b >> 4]; out += digits[b & 15]; }
        return out;
    }
    static std::optional<Hash> FromHex(std::string const& text) {
        if (text.size() != 64) return std::nullopt;
        Hash out;
        for (size_t i = 0; i < 32; i++) {
            auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            int const a = digit(text[2 * i]), b = digit(text[2 * i + 1]);
            if (a < 0 || b < 0) return std::nullopt;
            out[i] = uint8_t(a << 4 | b);
        }
        return out;
    }

    std::vector<uint8_t> Encode(Message const& message) {
        std::vector<uint8_t> out{MAGIC[0], MAGIC[1], FORMAT, uint8_t(message.kind)};
        out.insert(out.end(), message.hash.begin(), message.hash.end());
        for (int i = 0; i < 8; i++) out.push_back(uint8_t(message.at >> (8 * i)));
        uint32_t height;
        std::memcpy(&height, &message.height, 4);
        for (int i = 0; i < 4; i++) out.push_back(uint8_t(height >> (8 * i)));
        std::string const name = message.name.substr(0, NAME);
        out.push_back(uint8_t(name.size()));
        out.insert(out.end(), name.begin(), name.end());
        size_t const count = std::min(message.bytes.size(), PIECE);
        out.push_back(uint8_t(count)); out.push_back(uint8_t(count >> 8));
        out.insert(out.end(), message.bytes.begin(), message.bytes.begin() + ptrdiff_t(count));
        return out;
    }

    std::optional<Message> Decode(std::span<uint8_t const> bytes) {
        size_t at = 0;
        auto has = [&](size_t n) { return bytes.size() - at >= n; };
        if (!has(4) || bytes[0] != MAGIC[0] || bytes[1] != MAGIC[1] || bytes[2] != FORMAT) return std::nullopt;
        Message message;
        uint8_t const kind = bytes[3];
        if (kind < 1 || kind > 4) return std::nullopt;
        message.kind = Kind(kind);
        at = 4;
        if (!has(32 + 8 + 4 + 1)) return std::nullopt;
        std::copy_n(bytes.begin() + ptrdiff_t(at), 32, message.hash.begin()); at += 32;
        for (int i = 0; i < 8; i++) message.at |= uint64_t(bytes[at++]) << (8 * i);
        uint32_t height = 0;
        for (int i = 0; i < 4; i++) height |= uint32_t(bytes[at++]) << (8 * i);
        std::memcpy(&message.height, &height, 4);
        if (!(message.height >= 0 && message.height < 1000)) message.height = 0;
        size_t const named = bytes[at++];
        if (named > NAME || !has(named)) return std::nullopt;
        message.name.assign(reinterpret_cast<char const*>(bytes.data() + at), named); at += named;
        if (!has(2)) return std::nullopt;
        size_t const count = size_t(bytes[at]) | size_t(bytes[at + 1]) << 8; at += 2;
        if (count > PIECE || !has(count)) return std::nullopt;
        message.bytes.assign(bytes.begin() + ptrdiff_t(at), bytes.begin() + ptrdiff_t(at + count));
        return message;
    }

    void Library::Index() {
        {
            std::scoped_lock hold(lock);
            if (!read) {
                read = true;
                std::ifstream in(folder / "hashes.txt");
                std::string line;
                while (std::getline(in, line)) {
                    std::istringstream row(line);
                    std::string hex, name; uint64_t size; int64_t time;
                    if (!(row >> hex >> size >> time) || !std::getline(row >> std::ws, name)) continue;
                    if (auto hash = FromHex(hex)) known[name] = {size, time, *hash};
                }
            }
        }
        std::error_code error;
        for (auto const& entry : fs::directory_iterator(folder, error)) {
            if (!entry.is_regular_file(error) || !IsAvatar(entry.path())) continue;
            try { Look(entry.path(), false); } catch (std::exception const&) {}
        }
        std::scoped_lock hold(lock);
        Save();
    }

    Hash Library::Look(fs::path const& file, bool save) {
        std::error_code error;
        uint64_t const size = fs::file_size(file, error);
        if (error) throw std::runtime_error("can't be read: " + file.filename().string());
        int64_t const time = TimeOf(file);
        std::string const name = file.filename().string();
        {
            std::scoped_lock hold(lock);
            if (auto found = known.find(name); found != known.end() && found->second.size == size && found->second.time == time) return found->second.hash;
        }
        Hash const hash = Share::HashOf(file);
        std::scoped_lock hold(lock);
        if (file.parent_path() == folder) { known[name] = {size, time, hash}; if (save) Save(); }
        return hash;
    }

    Hash Library::HashOf(fs::path const& file) { return Look(file, true); }

    void Library::Save() {
        std::error_code error;
        fs::create_directories(folder, error);
        std::ofstream out(folder / "hashes.txt");
        for (auto const& [name, one] : known) if (fs::exists(folder / name, error)) out << Hex(one.hash) << ' ' << one.size << ' ' << one.time << ' ' << name << '\n';
    }

    std::optional<fs::path> Library::Find(Hash const& hash) {
        std::scoped_lock hold(lock);
        std::error_code error;
        for (auto const& [name, one] : known) if (one.hash == hash && fs::file_size(folder / name, error) == one.size && !error) return folder / name;
        return std::nullopt;
    }

    fs::path Library::Store(std::string const& given, std::vector<uint8_t> const& bytes, Hash const& hash) {
        if (auto there = Find(hash)) return *there;
        // Only a name, without folders or what file systems don't take
        std::string name;
        for (unsigned char c : fs::path(given).filename().string()) if (c >= 32 && !std::strchr("/\\:*?\"<>|", c)) name += char(c);
        while (!name.empty() && (name.front() == '.' || name.front() == ' ')) name.erase(name.begin());
        if (name.empty()) name = "shared";
        fs::path file = folder / name;
        if (!IsAvatar(file)) file += bytes.size() >= 2 && bytes[0] == 'P' && bytes[1] == 'K' ? ".qavatar" : ".avatar";
        std::error_code error;
        fs::create_directories(folder, error);
        if (fs::exists(file, error)) file = folder / (file.stem().string() + "-" + Hex(hash).substr(0, 8) + file.extension().string());
        fs::path const part = fs::path(file) += ".part";
        {
            std::ofstream out(part, std::ios::binary);
            out.write(reinterpret_cast<char const*>(bytes.data()), std::streamsize(bytes.size()));
            if (!out.flush()) { fs::remove(part, error); throw std::runtime_error("can't be written: " + file.filename().string()); }
        }
        fs::rename(part, file, error);
        if (error) { fs::remove(part, error); throw std::runtime_error("can't be written: " + file.filename().string()); }
        std::scoped_lock hold(lock);
        known[file.filename().string()] = {bytes.size(), TimeOf(file), hash};
        Save();
        return file;
    }

    Message Exchange::WearingMessage() const {
        Message message;
        message.kind = Kind::Wearing; message.hash = own.hash; message.at = own.size; message.name = own.name; message.height = own.height;
        return message;
    }

    void Exchange::Send(std::string const& to, Message message) { out.push_back({to, std::move(message)}); }

    void Exchange::Ask(Receiving& r) {
        Message want;
        want.kind = Kind::Want; want.hash = r.hash; want.at = r.data.size();
        r.acked = r.data.size(); r.quiet = 0;
        Send(r.from, std::move(want));
    }

    void Exchange::Wear(fs::path const& worn_, float height) {
        Worn now;
        if (!worn_.empty()) {
            std::error_code error;
            now.size = fs::file_size(worn_, error);
            if (error) now = {};
            else { now.hash = library.HashOf(worn_); now.name = worn_.filename().string(); now.height = height; }
        }
        bool const same = now.hash == own.hash && now.height == own.height;
        if (now.hash != own.hash) { sending.clear(); reading = {}; }
        file = now.size ? worn_ : fs::path{};
        own = now;
        if (!same) { Send("", WearingMessage()); again = AGAIN; }
    }

    void Exchange::Received(std::string const& from, Message const& message) {
        switch (message.kind) {
        case Kind::Wearing: {
            bool const knew = worn.contains(from);
            worn[from] = {message.hash, message.at, message.name, message.height};
            // Someone new learns at once what I wear
            if (!knew) Send(from, WearingMessage());
            if (None(message.hash) || message.at == 0 || message.at > LARGEST || failed[message.hash] >= 2) return;
            if (library.Find(message.hash) || receiving.contains(message.hash)) return;
            auto& r = receiving[message.hash] = {from, message.hash, message.at, message.name, {}, 0, 0};
            Ask(r);
            return;
        }
        case Kind::Want:
        case Kind::Got: {
            if (None(own.hash) || message.hash != own.hash || file.empty() || own.size > LARGEST) return;
            auto found = std::find_if(sending.begin(), sending.end(), [&](Sending const& s) { return s.to == from; });
            if (message.at >= own.size) { if (found != sending.end()) sending.erase(found); return; }
            if (found == sending.end()) { if (message.kind == Kind::Want) sending.push_back({from, message.at, message.at}); return; }
            if (message.kind == Kind::Want) found->acked = found->sent = message.at;
            else found->acked = std::max(found->acked, std::min(message.at, found->sent));
            return;
        }
        case Kind::Piece: {
            auto found = receiving.find(message.hash);
            if (found == receiving.end() || found->second.from != from) return;
            auto& r = found->second;
            // Out of order, or more than the file: asked again when it stalls
            if (message.at != r.data.size() || message.bytes.size() > r.size - r.data.size() || message.bytes.empty()) return;
            r.data.insert(r.data.end(), message.bytes.begin(), message.bytes.end());
            r.quiet = 0;
            bool const done = r.data.size() == r.size;
            if (done || r.data.size() - r.acked >= ACK) {
                Message got;
                got.kind = Kind::Got; got.hash = r.hash; got.at = r.data.size();
                r.acked = r.data.size();
                Send(from, std::move(got));
            }
            if (!done) return;
            Receiving const finished = std::move(r);
            receiving.erase(found);
            if (HashOf(std::span<uint8_t const>(finished.data)) != finished.hash) { failed[finished.hash]++; return; }
            try { library.Store(finished.name, finished.data, finished.hash); } catch (std::exception const&) { failed[finished.hash]++; }
            return;
        }
        }
    }

    void Exchange::Left(std::string const& player) {
        worn.erase(player);
        std::erase_if(sending, [&](Sending const& s) { return s.to == player; });
        for (auto at = receiving.begin(); at != receiving.end();) {
            auto& r = at->second;
            if (r.from != player) { ++at; continue; }
            auto other = std::find_if(worn.begin(), worn.end(), [&](auto const& one) { return one.second.hash == r.hash; });
            if (other == worn.end()) { at = receiving.erase(at); continue; }
            r.from = other->first;
            Ask(r);
            ++at;
        }
    }

    void Exchange::Clear() { worn.clear(); sending.clear(); receiving.clear(); out.clear(); again = 0; }

    std::vector<Exchange::Out> Exchange::Tick(float seconds, int budget) {
        again -= seconds;
        if (again <= 0) { again = AGAIN; Send("", WearingMessage()); }
        for (auto at = receiving.begin(); at != receiving.end();) {
            auto& r = at->second;
            r.quiet += seconds;
            if (r.quiet < STALLED) { ++at; continue; }
            // Asked again, of someone who still wears it
            if (auto now = worn.find(r.from); now == worn.end() || now->second.hash != r.hash) {
                auto other = std::find_if(worn.begin(), worn.end(), [&](auto const& one) { return one.second.hash == r.hash; });
                if (other == worn.end()) { at = receiving.erase(at); continue; }
                r.from = other->first;
            }
            Ask(r);
            ++at;
        }
        // In turns, so that everyone gets their avatar at the same pace
        for (bool more = true; more && budget > 0;) {
            more = false;
            for (auto& s : sending) {
                if (budget <= 0) break;
                if (s.sent >= own.size || s.sent >= s.acked + AHEAD) continue;
                if (!reading.is_open()) reading.open(file, std::ios::binary);
                Message piece;
                piece.kind = Kind::Piece; piece.hash = own.hash; piece.at = s.sent;
                piece.bytes.resize(size_t(std::min<uint64_t>(PIECE, own.size - s.sent)));
                reading.clear();
                reading.seekg(std::streamoff(s.sent));
                reading.read(reinterpret_cast<char*>(piece.bytes.data()), std::streamsize(piece.bytes.size()));
                if (size_t(reading.gcount()) != piece.bytes.size()) { sending.clear(); reading = {}; break; }
                s.sent += piece.bytes.size();
                Send(s.to, std::move(piece));
                budget--;
                more = true;
            }
        }
        return std::exchange(out, {});
    }

    std::optional<fs::path> Exchange::FileOf(std::string const& player) {
        auto found = worn.find(player);
        if (found == worn.end() || None(found->second.hash)) return std::nullopt;
        return library.Find(found->second.hash);
    }
    float Exchange::HeightOf(std::string const& player) { auto found = worn.find(player); return found == worn.end() ? 0 : found->second.height; }
    std::optional<float> Exchange::Coming(std::string const& player) {
        auto found = worn.find(player);
        if (found == worn.end()) return std::nullopt;
        auto r = receiving.find(found->second.hash);
        if (r == receiving.end() || !r->second.size) return std::nullopt;
        return float(r->second.data.size()) / float(r->second.size);
    }
}
