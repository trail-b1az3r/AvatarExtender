#pragma once
// Reads Unity asset bundles by the type trees they bring: enough for the objects, scripts and meshes of an avatar. Pictures are passed over.
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace AvatarExtender {
    /// Anything a type tree describes. What isn't there reads as nothing: 0, "" or an empty list.
    struct Value {
        double number = 0;
        int64_t whole = 0;
        std::string text;
        std::vector<std::pair<std::string, Value>> fields;
        std::vector<Value> items;
        /// Of meshes only: long rows of bytes as they are, such as corners and triangles
        std::vector<uint8_t> raw;

        Value const& operator[](char const* name) const;
        bool Has(char const* name) const;
        float Real(float otherwise = 0) const { return known ? static_cast<float>(number) : otherwise; }
        bool known = false;
    };

    struct Object { int32_t kind; Value value; };
    /// Unity's class number of a mesh. When asked for, its corners are in m_VertexData.m_DataSize.raw, wherever the bundle keeps them, its triangles in m_IndexBuffer.raw, older weights in m_Skin.raw, corners of blend shapes in m_Shapes.vertices.raw, and the year of its Unity in unity.
    constexpr int32_t MeshKind = 43;

    /// The objects of the kinds asked for (Unity's class numbers), by their number. Throws std::runtime_error when the file isn't a bundle or is damaged.
    /// The file can also be a zip with a bundle in it, as .qavatar files of the CustomAvatars mod on Quest are.
    std::map<int64_t, Object> ReadBundle(std::filesystem::path const& file, std::vector<int32_t> const& kinds);
    std::map<int64_t, Object> ReadBundle(std::vector<uint8_t> bytes, std::vector<int32_t> const& kinds);

    /// The Unity bundle itself: what is inside of a .qavatar's zip, or the bytes as they are
    std::vector<uint8_t> BundleOf(std::vector<uint8_t> bytes);

    std::vector<uint8_t> UnpackLz4(uint8_t const* from, size_t packed, size_t size);
    std::vector<uint8_t> UnpackLzma(uint8_t const* from, size_t packed, size_t size);
    /// Deflate without a header, as zips have it
    std::vector<uint8_t> Inflate(uint8_t const* from, size_t packed, size_t size);
}
