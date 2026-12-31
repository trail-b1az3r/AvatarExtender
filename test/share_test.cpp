// Players who show each other their avatars, without the game: what one says, the other hears. test/run.sh runs it.
#include <cstdio>
#include <functional>
#include <random>

#include "share.hpp"

using namespace AvatarExtender::Share;
namespace fs = std::filesystem;
static int failed_ = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); failed_++; } } while (0)

static std::vector<uint8_t> Bytes(size_t size, unsigned seed) {
    std::mt19937 random(seed);
    std::vector<uint8_t> out(size);
    for (auto& b : out) b = uint8_t(random());
    return out;
}
static void Write(fs::path const& file, std::vector<uint8_t> const& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<char const*>(bytes.data()), std::streamsize(bytes.size()));
}
static std::vector<uint8_t> Read(fs::path const& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

/// Players and what goes between them, as the server passes it on. lose: whether a message gets lost on the way
struct Room {
    struct Player { std::string name; std::unique_ptr<Library> library; std::unique_ptr<Exchange> exchange; };
    std::vector<Player> players;
    std::function<bool(std::string const& from, std::string const& to, Message const&)> lose = [](auto&&...) { return false; };
    size_t sent = 0;

    Exchange& Add(std::string const& name, fs::path const& folder) {
        auto library = std::make_unique<Library>(folder);
        library->Index();
        auto exchange = std::make_unique<Exchange>(*library);
        auto& made = *exchange;
        players.push_back({name, std::move(library), std::move(exchange)});
        return made;
    }
    Exchange& operator[](std::string const& name) { for (auto& p : players) if (p.name == name) return *p.exchange; throw std::runtime_error(name); }
    /// Some seconds of play, a frame at a time
    void Play(float seconds, int budget = 8) {
        for (float t = 0; t < seconds; t += 1 / 72.f) {
            for (auto& p : players) for (auto const& out : p.exchange->Tick(1 / 72.f, budget)) {
                // Through the wire and back, as the packet does it
                auto const wire = Encode(out.message);
                auto const back = Decode(wire);
                CHECK(back.has_value());
                for (auto& q : players) {
                    if (&q == &p || (!out.to.empty() && out.to != q.name)) continue;
                    if (lose(p.name, q.name, *back)) continue;
                    sent++;
                    q.exchange->Received(p.name, *back);
                }
            }
        }
    }
};

int main() {
    // FIPS 180-2's examples
    CHECK(Hex(HashOf(std::span<uint8_t const>{})) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    std::string const abc = "abc", long_ = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(Hex(HashOf(std::span(reinterpret_cast<uint8_t const*>(abc.data()), abc.size()))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Hex(HashOf(std::span(reinterpret_cast<uint8_t const*>(long_.data()), long_.size()))) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // Messages come back as they went, and anything else isn't one
    Message piece{Kind::Piece, HashOf(std::span<uint8_t const>(Bytes(5, 1))), 123456789012ull, "Miku.qavatar", 172.5f, Bytes(PIECE, 2)};
    auto const back = Decode(Encode(piece));
    CHECK(back && back->kind == Kind::Piece && back->hash == piece.hash && back->at == piece.at && back->name == piece.name && back->height == piece.height && back->bytes == piece.bytes);
    CHECK(!Decode(Bytes(300, 3)));
    auto cut = Encode(piece); cut.resize(cut.size() - 1);
    CHECK(!Decode(cut));
    for (size_t n = 0; n < 60; n++) { auto part = Encode(piece); part.resize(n); CHECK(!Decode(part)); }

    fs::path const root = fs::temp_directory_path() / "avatarextender-share-test";
    fs::remove_all(root);
    auto const avatar = Bytes(3 * AHEAD + 777, 4), other = Bytes(20000, 5);
    Write(root / "a" / "Mine.qavatar", avatar);
    Write(root / "b" / "Theirs.avatar", other);
    // The other one has a file of that name already, which is something else
    Write(root / "b" / "Mine.qavatar", Bytes(10, 6));

    {
        Room room;
        auto& a = room.Add("a", root / "a");
        auto& b = room.Add("b", root / "b");
        a.Wear(root / "a" / "Mine.qavatar", 165);
        b.Wear(root / "b" / "Theirs.avatar");
        room.Play(.1f);
        CHECK(b.Coming("a").has_value());
        room.Play(10);
        // Each has the other's now, among their own, and knows how tall it was made
        auto const there = b.FileOf("a");
        CHECK(there && there->parent_path() == root / "b" && there->filename() != "Mine.qavatar" && Read(*there) == avatar);
        CHECK(Read(root / "b" / "Mine.qavatar").size() == 10);
        CHECK(b.HeightOf("a") == 165 && a.HeightOf("b") == 0);
        auto const theirs = a.FileOf("b");
        CHECK(theirs && Read(*theirs) == other);
        CHECK(!b.Coming("a"));

        // Nothing more is sent once both have them, but what they wear now and then
        size_t const before = room.sent;
        room.Play(11);
        CHECK(room.sent - before <= 6);

        // Found again by what is in it, also by a new library: nothing is sent then
        Library again(root / "b");
        again.Index();
        CHECK(again.Find(HashOf(std::span<uint8_t const>(avatar))) == there);

        // Someone else who takes no part. Then one stops wearing a custom avatar
        a.Wear({});
        room.Play(.5f);
        CHECK(!b.FileOf("a"));
        b.Left("a");
        CHECK(!b.FileOf("a"));
    }

    {
        // A message that gets lost: the file comes all the same, by asking again
        fs::remove_all(root / "c");
        Room room;
        auto& a = room.Add("a", root / "a");
        auto& c = room.Add("c", root / "c");
        int lost = 0;
        room.lose = [&](std::string const&, std::string const&, Message const& m) { if (m.kind != Kind::Piece || m.at != 5 * PIECE || lost) return false; lost++; return true; };
        a.Wear(root / "a" / "Mine.qavatar");
        room.Play(20);
        CHECK(lost == 1);
        auto const there = c.FileOf("a");
        CHECK(there && Read(*there) == avatar);
    }

    {
        // Someone who sends something other than what they said: nothing is kept, and it isn't asked for over and over
        fs::remove_all(root / "d");
        Room room;
        auto& a = room.Add("a", root / "a");
        auto& d = room.Add("d", root / "d");
        room.lose = [&](std::string const& from, std::string const&, Message const& m) {
            if (from == "a" && m.kind == Kind::Piece && m.at == 0) { auto bad = m; bad.bytes[0] ^= 1; room.players[1].exchange->Received("a", bad); return true; }
            return false;
        };
        a.Wear(root / "a" / "Mine.qavatar");
        room.Play(40);
        CHECK(!d.FileOf("a"));
        CHECK(!fs::exists(root / "d") || std::distance(fs::directory_iterator(root / "d"), fs::directory_iterator{}) <= 1);
    }

    {
        // The one who sends leaves halfway, and someone else who wears the same avatar sends the rest
        fs::remove_all(root / "e"); fs::remove_all(root / "f");
        Write(root / "f" / "Same.qavatar", avatar);
        Room room;
        auto& a = room.Add("a", root / "a");
        auto& f = room.Add("f", root / "f");
        auto& e = room.Add("e", root / "e");
        a.Wear(root / "a" / "Mine.qavatar");
        f.Wear(root / "f" / "Same.qavatar");
        room.Play(.3f);
        CHECK(e.Coming("a").value_or(0) > 0 && e.Coming("a").value_or(1) < 1);
        room.players.erase(room.players.begin());
        e.Left("a"); f.Left("a");
        room.Play(10);
        auto const there = e.FileOf("f");
        CHECK(there && Read(*there) == avatar);
    }

    {
        // Too large to send: said all the same, so those who have it show it
        Room room;
        auto& g = room.Add("g", root / "g");
        Message huge{Kind::Wearing, HashOf(std::span<uint8_t const>(other)), LARGEST + 1, "Huge.avatar", 0, {}};
        g.Received("h", huge);
        CHECK(!g.Coming("h"));
    }

    fs::remove_all(root);
    std::puts(failed_ ? "Some checks failed in sharing" : "All checks passed in sharing");
    return failed_ != 0;
}
