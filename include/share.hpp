#pragma once
// Players with this mod show each other their avatars in multiplayer: each says which one they wear, and sends its file to those that don't have it.
// This is all of it that works without the game: the messages, the sending in pieces, and the avatars kept by what is in them. Works without the game.
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AvatarExtender::Share {
    /// SHA-256 of what is in a file: the same avatar has it whatever its file is called
    using Hash = std::array<uint8_t, 32>;
    Hash HashOf(std::span<uint8_t const> bytes);
    /// Throws std::runtime_error when the file can't be read
    Hash HashOf(std::filesystem::path const& file);
    std::string Hex(Hash const& hash);
    inline bool None(Hash const& hash) { for (auto b : hash) if (b) return false; return true; }

    /// A piece of a file is this large at most, so that a message fits into one packet
    constexpr size_t PIECE = 1000;
    /// Larger avatars aren't sent or taken
    constexpr uint64_t LARGEST = 96ull << 20;
    /// How far a sender is ahead of what the other player said they have, and how often they say it
    constexpr uint64_t AHEAD = 256 << 10, ACK = 64 << 10;
    /// Seconds without a piece before asking again, and between saying again what is worn
    constexpr float STALLED = 8, AGAIN = 5;

    enum class Kind : uint8_t {
        /// What I wear now: no hash for no custom avatar. height: how tall I made it, in cm, or 0 when it has its own size
        Wearing = 1,
        /// I don't have it: send from `at` on, also what was sent after it already
        Want = 2,
        /// A piece of the file from `at` on
        Piece = 3,
        /// I have everything before `at`
        Got = 4,
    };

    struct Message {
        Kind kind = Kind::Wearing;
        Hash hash{};
        /// Wearing: the file's size. Want and Piece: where in the file
        uint64_t at = 0;
        std::string name;
        float height = 0;
        std::vector<uint8_t> bytes;
    };
    std::vector<uint8_t> Encode(Message const& message);
    /// Nothing when it isn't a message of this mod, or of a newer version of it
    std::optional<Message> Decode(std::span<uint8_t const> bytes);

    /// The avatars that are there, found by what is in them, and where new ones go. Safe from any thread.
    class Library {
    public:
        explicit Library(std::filesystem::path folder) : folder(std::move(folder)) {}
        /// Looks at all the files once, which takes a while for many. What was looked at before is in hashes.txt beside them.
        void Index();
        std::optional<std::filesystem::path> Find(Hash const& hash);
        /// Throws std::runtime_error when the file can't be read
        Hash HashOf(std::filesystem::path const& file);
        /// Keeps a file that came from another player among the avatars, under its name unless another file has that. Its path.
        std::filesystem::path Store(std::string const& name, std::vector<uint8_t> const& bytes, Hash const& hash);
        std::filesystem::path const& Folder() const { return folder; }

    private:
        struct Known { uint64_t size; int64_t time; Hash hash; };
        Hash Look(std::filesystem::path const& file, bool save);
        void Save();
        std::filesystem::path folder;
        std::mutex lock;
        std::map<std::string, Known> known;
        bool read = false;
    };

    /// Whose avatar is which and what has to be sent to whom: one for the player, fed with what comes from the others
    class Exchange {
    public:
        struct Out {
            /// The player it goes to. Empty: everyone
            std::string to;
            Message message;
        };
        explicit Exchange(Library& library) : library(library) {}

        /// The avatar worn now, or none: an empty path
        void Wear(std::filesystem::path const& file, float height = 0);
        void Received(std::string const& from, Message const& message);
        void Left(std::string const& player);
        void Clear();
        /// On by some seconds: what to send now. budget: how many pieces at most, for everyone together
        std::vector<Out> Tick(float seconds, int budget);

        /// The file of what a player wears, once it is here
        std::optional<std::filesystem::path> FileOf(std::string const& player);
        float HeightOf(std::string const& player);
        /// How much of a player's avatar is here, from 0 to 1, while it is coming
        std::optional<float> Coming(std::string const& player);

    private:
        struct Worn { Hash hash{}; uint64_t size = 0; std::string name; float height = 0; };
        struct Sending { std::string to; uint64_t acked = 0, sent = 0; };
        struct Receiving { std::string from; Hash hash; uint64_t size; std::string name; std::vector<uint8_t> data; uint64_t acked = 0; float quiet = 0; };
        void Send(std::string const& to, Message message);
        void Ask(Receiving& receiving);
        Message WearingMessage() const;

        Library& library;
        std::filesystem::path file;
        Worn own;
        std::ifstream reading;
        std::map<std::string, Worn> worn;
        std::vector<Sending> sending;
        std::map<Hash, Receiving> receiving;
        /// Files that came wrong: not asked for again, so that a player who sends something else can't keep everyone busy
        std::map<Hash, int> failed;
        std::vector<Out> out;
        float again = 0;
    };
}
