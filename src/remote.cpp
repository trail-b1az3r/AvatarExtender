// In multiplayer: your avatar sent to other players with this mod, and theirs shown instead of the game's figures.
// What comes and goes is MultiplayerCore's packets, which BeatTogether passes on. How and when is src/share.cpp, and how an avatar is posed is src/main.cpp (MovePuppet).
// The game's own figure of a player stays for those without this mod, and for avatars that have no humanoid skeleton or can't be read.
#include "remote.hpp"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "BeatSaber/AvatarCore/MultiplayerAvatarPoseController.hpp"
#include "BeatSaber/BeatAvatarSDK/BeatAvatarVisualController.hpp"
#include "GlobalNamespace/IConnectedPlayer.hpp"
#include "GlobalNamespace/IMultiplayerSessionManager.hpp"
#include "LiteNetLib/Utils/NetDataReader.hpp"
#include "LiteNetLib/Utils/NetDataWriter.hpp"
#include "UnityEngine/Animator.hpp"
#include "UnityEngine/AssetBundle.hpp"
#include "UnityEngine/AssetBundleCreateRequest.hpp"
#include "UnityEngine/AssetBundleRequest.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"
#include "Zenject/DiContainer.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/logging.hpp"
#include "bundle.hpp"
#include "custom-types/shared/macros.hpp"
#include "lapiz/shared/zenject/Zenjector.hpp"
#include "menu.hpp"
#include "multiplayer-core/shared/Networking/Abstractions/MpPacket.hpp"
#include "multiplayer-core/shared/Networking/MpPacketSerializer.hpp"
#include "physics.hpp"
#include "puppet.hpp"
#include "share.hpp"

/// What one player says to another: a message of src/share.cpp
DECLARE_CLASS_CUSTOM(AvatarExtender, AvatarExtenderPacket, MultiplayerCore::Networking::Abstractions::MpPacket) {
    DECLARE_INSTANCE_FIELD(ArrayW<uint8_t>, data);
    DECLARE_OVERRIDE_METHOD_MATCH(void, Serialize, &::LiteNetLib::Utils::INetSerializable::Serialize, LiteNetLib::Utils::NetDataWriter* writer);
    DECLARE_OVERRIDE_METHOD_MATCH(void, Deserialize, &::LiteNetLib::Utils::INetSerializable::Deserialize, LiteNetLib::Utils::NetDataReader* reader);
    DECLARE_CTOR(ctor);
};
DEFINE_TYPE(AvatarExtender, AvatarExtenderPacket);

void AvatarExtender::AvatarExtenderPacket::ctor() {}

void AvatarExtender::AvatarExtenderPacket::Serialize(LiteNetLib::Utils::NetDataWriter* writer) { writer->PutBytesWithLength(data ? data : ArrayW<uint8_t>(il2cpp_array_size_t(0))); }
void AvatarExtender::AvatarExtenderPacket::Deserialize(LiteNetLib::Utils::NetDataReader* reader) { data = reader->GetBytesWithLength(); }

namespace AvatarExtender {
    namespace fs = std::filesystem;
    static constexpr auto logger = Paper::ConstLoggerContext(MOD_ID "-share");
    using Serializer = MultiplayerCore::Networking::MpPacketSerializer;

    /// Pieces sent each frame at most, to everyone together: about half a megabyte a second
    static constexpr int BUDGET = 8;
    /// An avatar that nobody wears any more stays loaded for a while, in case they put it on again
    static constexpr float KEPT = 30;

    static Serializer* serializer = nullptr;
    static GlobalNamespace::IMultiplayerSessionManager* session = nullptr;
    static std::unique_ptr<Share::Library> library;
    static std::unique_ptr<Share::Exchange> exchange;
    static bool talking = false;

    /// The worn avatar is told to the others once its hash is known, which takes a moment for a large one the first time
    struct Hashing { fs::path file; float height = 0; std::atomic<bool> done = false; };
    static std::shared_ptr<Hashing> hashing;
    static fs::path told;
    static float toldHeight = -1;

    static Vec From(UnityEngine::Vector3 v) { return {v.x, v.y, v.z}; }
    static Quat From(UnityEngine::Quaternion q) { return {q.x, q.y, q.z, q.w}; }
    static Pose PoseOf(UnityEngine::Transform* of) { return {From(of->get_position()), From(of->get_rotation()), of->get_lossyScale().x}; }

    /// An avatar's file as Unity has it, and the bones that move in it, read beside the game
    struct Loaded {
        struct Read { std::mutex lock; bool done = false; fs::path bundle; std::shared_ptr<Physics const> physics; std::string why; };
        fs::path file;
        std::shared_ptr<Read> read = std::make_shared<Read>();
        SafePtr<UnityEngine::AssetBundleCreateRequest> opening;
        SafePtrUnity<UnityEngine::AssetBundle> bundle;
        SafePtr<UnityEngine::AssetBundleRequest> loading;
        SafePtrUnity<UnityEngine::GameObject> prefab;
        std::shared_ptr<Physics const> physics;
        bool failed = false, opened = false;
        float unused = 0;
    };
    static std::map<fs::path, std::shared_ptr<Loaded>> loaded;

    /// The avatar of a player, shown where the game had its figure of them
    struct Shown {
        std::string player;
        fs::path file;
        SafePtrUnity<BeatSaber::AvatarCore::MultiplayerAvatarPoseController> pose;
        std::shared_ptr<Loaded> from;
        SafePtrUnity<UnityEngine::GameObject> object;
        std::shared_ptr<Puppet> puppet;
        std::vector<SafePtrUnity<UnityEngine::Renderer>> hidden;
        bool failed = false, spawned = false;
    };
    static std::map<std::string, Shown> shown;
    static SafePtrUnity<UnityEngine::GameObject> holder;
    static float scan = 0;

    static fs::path Cache() { return AvatarsFolder().parent_path().parent_path() / "avatarextender" / "Bundles"; }

    static std::shared_ptr<Loaded> Load(fs::path const& file) {
        if (auto found = loaded.find(file); found != loaded.end()) return found->second;
        auto made = std::make_shared<Loaded>();
        made->file = file;
        float const jiggle = Chosen().jiggle;
        std::thread([file, into = made->read, jiggle] {
            fs::path bundle = file;
            std::shared_ptr<Physics const> physics;
            std::string why;
            try {
                // A .qavatar is a zip around the bundle, and Unity only opens the bundle
                std::ifstream in(file, std::ios::binary);
                std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
                if (bytes.size() >= 2 && bytes[0] == 'P' && bytes[1] == 'K') {
                    auto const inside = BundleOf(std::move(bytes));
                    bundle = Cache() / (Share::Hex(Share::HashOf(std::span<uint8_t const>(inside))) + ".bundle");
                    std::error_code error;
                    if (!fs::exists(bundle, error)) {
                        fs::create_directories(bundle.parent_path(), error);
                        fs::path const part = fs::path(bundle) += ".part";
                        std::ofstream(part, std::ios::binary).write(reinterpret_cast<char const*>(inside.data()), std::streamsize(inside.size()));
                        fs::rename(part, bundle, error);
                    }
                }
                auto read = ReadPhysics(file, true);
                AddJiggle(read, jiggle);
                physics = std::make_shared<Physics const>(std::move(read));
                if (!physics->figure) why = "it has no humanoid skeleton";
            } catch (std::exception const& error) { why = error.what(); }
            std::scoped_lock hold(into->lock);
            into->bundle = bundle; into->physics = std::move(physics); into->why = why; into->done = true;
        }).detach();
        loaded[file] = made;
        return made;
    }

    static bool IsGameObject(UnityEngine::Object* object) {
        return object && il2cpp_functions::class_is_assignable_from(classof(UnityEngine::GameObject*), il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(object)));
    }

    /// One step on with opening a file, without waiting for anything
    static void Step(Loaded& one) {
        if (one.failed || one.prefab) return;
        if (!one.physics) {
            std::scoped_lock hold(one.read->lock);
            if (!one.read->done) return;
            if (!one.read->physics || !one.read->physics->figure) { one.failed = true; logger.warn("{} isn't shown: {}", one.file.filename().string(), one.read->why); return; }
            one.physics = one.read->physics;
        }
        if (!one.opened) {
            one.opened = true;
            one.opening = UnityEngine::AssetBundle::LoadFromFileAsync(one.read->bundle.string());
            return;
        }
        if (!one.bundle) {
            if (!one.opening || !one.opening->get_isDone()) return;
            one.bundle = one.opening->get_assetBundle().unsafePtr();
            if (!one.bundle) {
                // Unity opens a bundle only once: CustomAvatars has it open for the player's own avatar, which is copied then
                std::error_code error;
                auto const worn = WornFile();
                bool same = false;
                try { same = !worn.empty() && library->HashOf(worn) == library->HashOf(one.file); } catch (std::exception const&) {}
                if (auto* own = same ? WornObject() : nullptr) { one.prefab = own; return; }
                one.failed = true;
                logger.warn("Unity can't open {}", one.file.filename().string());
                return;
            }
            std::string chosen;
            auto const names = one.bundle->GetAllAssetNames();
            for (auto const& name : names) {
                std::string const text(name);
                if (text.ends_with("_customavatar.prefab")) { chosen = text; break; }
                if (chosen.empty() && text.ends_with(".prefab")) chosen = text;
            }
            if (chosen.empty()) { one.failed = true; logger.warn("There is no avatar in {}", one.file.filename().string()); return; }
            one.loading = one.bundle->LoadAssetAsync(chosen, csTypeOf(UnityEngine::GameObject*));
            return;
        }
        if (!one.loading || !one.loading->get_isDone()) return;
        auto asset = one.loading->get_asset();
        if (!IsGameObject(asset.unsafePtr())) { one.failed = true; logger.warn("There is no avatar in {}", one.file.filename().string()); return; }
        one.prefab = reinterpret_cast<UnityEngine::GameObject*>(asset.unsafePtr());
    }

    static void Remove(Shown& one) {
        for (auto& renderer : one.hidden) if (renderer) renderer->set_enabled(true);
        one.hidden.clear();
        if (one.object) UnityEngine::Object::Destroy(one.object.ptr());
        one.object = nullptr;
        one.puppet.reset();
    }

    /// The game's figure of the player, which the avatar stands in for
    static void Hide(Shown& one) {
        auto* place = one.pose->get_transform().ptr();
        auto figures = one.pose->get_gameObject()->GetComponentsInChildren<BeatSaber::BeatAvatarSDK::BeatAvatarVisualController*>(true);
        if (figures.size() == 0 && place->get_parent()) figures = place->get_parent()->get_gameObject()->GetComponentsInChildren<BeatSaber::BeatAvatarSDK::BeatAvatarVisualController*>(true);
        for (auto figure : figures) {
            if (!figure) continue;
            for (auto renderer : figure->get_gameObject()->GetComponentsInChildren<UnityEngine::Renderer*>(true)) {
                if (!renderer || !renderer->get_enabled()) continue;
                renderer->set_enabled(false);
                one.hidden.emplace_back(renderer);
            }
        }
    }

    /// The avatar made from its file, without any of its scripts: this mod is the only one that moves it
    static void Spawn(Shown& one) {
        auto& from = *one.from;
        if (!holder) {
            holder = UnityEngine::GameObject::New_ctor("AvatarExtender other players");
            holder->SetActive(false);
            UnityEngine::Object::DontDestroyOnLoad(holder.ptr());
        }
        // Made where nothing is active, so that none of its scripts starts before they are taken off
        auto* object = UnityEngine::Object::Instantiate(from.prefab.ptr(), holder->get_transform().ptr(), false);
        if (!object) { one.failed = true; return; }
        for (auto script : object->GetComponentsInChildren<UnityEngine::MonoBehaviour*>(true)) if (script) UnityEngine::Object::DestroyImmediate(script);
        for (auto animator : object->GetComponentsInChildren<UnityEngine::Animator*>(true)) if (animator) animator->set_enabled(false);
        object->set_name("AvatarExtender " + one.player);
        one.puppet = MakePuppet(from.physics, object);
        if (!one.puppet) { UnityEngine::Object::Destroy(object); one.failed = true; logger.warn("{} can't be moved", one.file.filename().string()); return; }
        object->get_transform()->SetParent(nullptr, false);
        one.object = object;
        one.spawned = true;
        Hide(one);
        logger.info("Showing {} for a player", one.file.filename().string());
    }

    static void HideAll() {
        for (auto& [player, one] : shown) Remove(one);
        shown.clear();
    }

    /// Which players are there, and which of their avatars are here to be shown
    static void Scan(float seconds) {
        std::map<std::string, BeatSaber::AvatarCore::MultiplayerAvatarPoseController*> poses;
        for (auto pose : UnityEngine::Object::FindObjectsOfType<BeatSaber::AvatarCore::MultiplayerAvatarPoseController*>()) {
            if (!pose || !pose->get_isActiveAndEnabled()) continue;
            auto* player = pose->_connectedPlayer;
            if (!player || player->get_isMe()) continue;
            poses[std::string(player->get_userId())] = pose;
        }
        for (auto at = shown.begin(); at != shown.end();) {
            auto& one = at->second;
            auto const there = poses.find(one.player);
            auto const file = exchange->FileOf(one.player);
            // Gone with its scene
            bool const lost = one.spawned && !one.object;
            if (there == poses.end() || !file || *file != one.file || !one.pose || one.pose.ptr() != there->second || lost) { Remove(one); at = shown.erase(at); }
            else ++at;
        }
        for (auto const& [player, pose] : poses) {
            if (shown.contains(player)) continue;
            auto const file = exchange->FileOf(player);
            if (!file) continue;
            auto& one = shown[player];
            one.player = player; one.file = *file; one.pose = pose; one.from = Load(*file);
        }
        std::set<Loaded*> used;
        for (auto& [player, one] : shown) {
            if (one.failed) continue;
            used.insert(one.from.get());
            Step(*one.from);
            if (one.from->failed) { one.failed = true; continue; }
            if (one.from->prefab && !one.object) Spawn(one);
            // The game may switch its figure on again
            for (auto& renderer : one.hidden) if (renderer && renderer->get_enabled()) renderer->set_enabled(false);
        }
        for (auto at = loaded.begin(); at != loaded.end();) {
            auto& one = *at->second;
            if (used.contains(&one)) { one.unused = 0; ++at; continue; }
            one.unused += seconds;
            if (one.unused < KEPT) { ++at; continue; }
            if (one.bundle) one.bundle->Unload(true);
            at = loaded.erase(at);
        }
    }

    static void Send(Share::Exchange::Out const& out) {
        auto const bytes = Share::Encode(out.message);
        auto* packet = Serializer::ObtainPacket<AvatarExtenderPacket*>();
        ArrayW<uint8_t> data(il2cpp_array_size_t(bytes.size()));
        std::copy(bytes.begin(), bytes.end(), data.begin());
        packet->data = data;
        if (out.to.empty()) { serializer->Send(packet); return; }
        if (auto* player = session->GetPlayerByUserId(out.to)) serializer->SendToPlayer(packet, player);
    }

    static void Received(AvatarExtenderPacket* packet, GlobalNamespace::IConnectedPlayer* player) {
        try {
            if (!talking || !exchange || !packet || !packet->data || !player || player->get_isMe()) return;
            auto const message = Share::Decode(std::span<uint8_t const>(packet->data.begin(), packet->data.size()));
            if (message) exchange->Received(std::string(player->get_userId()), *message);
        } catch (std::exception const& error) { logger.warn("A message from another player was dropped: {}", error.what()); }
    }

    /// Each time the menu is made: MultiplayerCore's packets, which stay the same for as long as the game runs
    static void Connect(Zenject::DiContainer* container) {
        auto* found = reinterpret_cast<Serializer*>(container->TryResolve(csTypeOf(Serializer*)));
        session = reinterpret_cast<GlobalNamespace::IMultiplayerSessionManager*>(container->TryResolve(csTypeOf(GlobalNamespace::IMultiplayerSessionManager*)));
        if (!found || !session) { logger.warn("MultiplayerCore isn't there, so avatars aren't shared"); return; }
        if (found == serializer) return;
        serializer = found;
        serializer->RegisterCallback<AvatarExtenderPacket*>(std::function<void(AvatarExtenderPacket*, GlobalNamespace::IConnectedPlayer*)>(Received));
        logger.info("Avatars are shared with other players who have AvatarExtender");
    }

    void StartSharing() {
        library = std::make_unique<Share::Library>(AvatarsFolder());
        exchange = std::make_unique<Share::Exchange>(*library);
        std::thread([at = library.get()] { try { at->Index(); } catch (std::exception const& error) { logger.warn("The avatars can't all be looked at: {}", error.what()); } }).detach();
        Lapiz::Zenject::Zenjector::Get()->Install(Lapiz::Zenject::Location::Menu, [](Zenject::DiContainer* container) {
            try { Connect(container); } catch (std::exception const& error) { logger.warn("Avatars aren't shared: {}", error.what()); }
        });
    }

    void SharingUpdate(float seconds) {
        static bool broken = false;
        if (broken || !exchange) return;
        try {
            bool const now = Chosen().share && serializer && session && session->get_isConnected();
            if (!now) {
                if (talking) { exchange->Clear(); HideAll(); told.clear(); toldHeight = -1; talking = false; }
                return;
            }
            talking = true;
            // What I wear, once its hash is known
            fs::path const file = WornFile();
            float const height = Chosen().fit ? Chosen().height : 0;
            if ((file != told || height != toldHeight) && (!hashing || hashing->file != file || hashing->height != height)) {
                hashing = std::make_shared<Hashing>();
                hashing->file = file; hashing->height = height;
                if (file.empty()) hashing->done = true;
                else std::thread([into = hashing, at = library.get()] { try { at->HashOf(into->file); } catch (std::exception const&) {} into->done = true; }).detach();
            }
            if (hashing && hashing->done) {
                std::error_code error;
                try { exchange->Wear(fs::exists(hashing->file, error) ? hashing->file : fs::path{}, hashing->height); } catch (std::exception const&) { exchange->Wear({}); }
                told = hashing->file; toldHeight = hashing->height;
                hashing.reset();
            }
            // Who left
            std::set<std::string> there;
            int const count = session->get_connectedPlayerCount();
            for (int i = 0; i < count; i++) if (auto* player = session->GetConnectedPlayer(i)) there.insert(std::string(player->get_userId()));
            static std::set<std::string> before;
            for (auto const& player : before) if (!there.contains(player)) exchange->Left(player);
            before = there;
            for (auto const& out : exchange->Tick(seconds, BUDGET)) Send(out);
            scan -= seconds;
            if (scan <= 0) { scan = .5f; Scan(.5f); }
        } catch (std::exception const& error) {
            broken = true;
            logger.error("Sharing avatars stopped: {}", error.what());
            HideAll();
        }
    }

    void SharingFrame(float seconds) {
        if (shown.empty()) return;
        try {
            for (auto& [player, one] : shown) {
                if (!one.puppet || !one.object || !one.pose) continue;
                auto head = one.pose->_headTransform;
                if (!head) continue;
                std::optional<Pose> sabers[2];
                UnityW<UnityEngine::Transform> held[2]{one.pose->_leftSaberTransform, one.pose->_rightSaberTransform};
                for (int k = 0; k < 2; k++) if (held[k]) sabers[k] = PoseOf(held[k].ptr());
                Pose const at = PoseOf(head.ptr());
                // Where the player stands, which isn't above their head
                float const floor = std::min(one.pose->get_transform()->get_position().y, at.position.y - .9f);
                if (!MovePuppet(*one.puppet, at, sabers, floor, exchange->HeightOf(player), seconds)) { Remove(one); one.failed = true; }
            }
        } catch (std::exception const& error) {
            logger.error("Other players' avatars can't be moved: {}", error.what());
            HideAll();
        }
    }
}
