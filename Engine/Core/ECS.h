#pragma once

#include "Core/Math.h"
#include "Core/Types.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nova {

using EntityId = u32;
inline constexpr EntityId kInvalidEntity = 0;

struct NameComponent {
    std::string name;
};

struct TransformComponent {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::Identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};

    [[nodiscard]] Mat4 ToMatrix() const noexcept {
        return Mat4::TRS(position, rotation, scale);
    }
};

struct MeshRendererComponent {
    u32 meshId = 0;
    Vec4 baseColor{0.8f, 0.8f, 0.8f, 1.0f};
    f32 metallic = 0.0f;
    f32 roughness = 0.5f;
    u8 minQualityTier = 0; // 0=LOW, 1=MED, 2=HIGH, 3=ULTRA
    AABB localBounds{};
};

struct LightComponent {
    Vec3 direction{-0.45f, -0.78f, -0.43f};
    Vec3 color{1.0f, 0.96f, 0.88f};
    f32 intensity = 3.2f;
};

struct IPool {
    virtual ~IPool() = default;
    virtual void Remove(EntityId e) = 0;
};

template <typename T>
class ComponentPool final : public IPool {
public:
    T& Emplace(EntityId e, const T& component) {
        if (auto it = indexMap_.find(e); it != indexMap_.end()) {
            data_[it->second] = component;
            return data_[it->second];
        }
        const std::size_t idx = data_.size();
        entities_.push_back(e);
        data_.push_back(component);
        indexMap_[e] = idx;
        return data_.back();
    }

    [[nodiscard]] T* Get(EntityId e) noexcept {
        auto it = indexMap_.find(e);
        if (it == indexMap_.end()) return nullptr;
        return &data_[it->second];
    }

    [[nodiscard]] const T* Get(EntityId e) const noexcept {
        auto it = indexMap_.find(e);
        if (it == indexMap_.end()) return nullptr;
        return &data_[it->second];
    }

    void Remove(EntityId e) override {
        auto it = indexMap_.find(e);
        if (it == indexMap_.end()) return;
        const std::size_t idx = it->second;
        const std::size_t last = data_.size() - 1;
        if (idx != last) {
            data_[idx] = std::move(data_[last]);
            entities_[idx] = entities_[last];
            indexMap_[entities_[idx]] = idx;
        }
        data_.pop_back();
        entities_.pop_back();
        indexMap_.erase(it);
    }

    [[nodiscard]] std::vector<EntityId>& Entities() noexcept { return entities_; }
    [[nodiscard]] const std::vector<EntityId>& Entities() const noexcept { return entities_; }
    [[nodiscard]] std::vector<T>& Data() noexcept { return data_; }
    [[nodiscard]] const std::vector<T>& Data() const noexcept { return data_; }
    [[nodiscard]] std::size_t Size() const noexcept { return data_.size(); }

private:
    std::vector<EntityId> entities_;
    std::vector<T> data_;
    std::unordered_map<EntityId, std::size_t> indexMap_;
};

class Registry {
public:
    EntityId CreateEntity(std::string_view name = "") {
        const EntityId id = nextId_++;
        alive_.push_back(id);
        if (!name.empty()) {
            Add<NameComponent>(id, NameComponent{std::string(name)});
        }
        return id;
    }

    void DestroyEntity(EntityId e) {
        for (auto& [typeId, pool] : pools_) {
            (void)typeId;
            pool->Remove(e);
        }
        for (std::size_t i = 0; i < alive_.size(); ++i) {
            if (alive_[i] == e) {
                alive_[i] = alive_.back();
                alive_.pop_back();
                break;
            }
        }
    }

    template <typename T>
    T& Add(EntityId e, const T& component) {
        return GetOrCreatePool<T>().Emplace(e, component);
    }

    template <typename T>
    [[nodiscard]] T* Get(EntityId e) noexcept {
        return GetOrCreatePool<T>().Get(e);
    }

    template <typename T>
    [[nodiscard]] const T* Get(EntityId e) const noexcept {
        const u32 tid = TypeId<T>();
        auto it = pools_.find(tid);
        if (it == pools_.end()) return nullptr;
        return static_cast<const ComponentPool<T>*>(it->second.get())->Get(e);
    }

    template <typename T>
    [[nodiscard]] ComponentPool<T>& Pool() {
        return GetOrCreatePool<T>();
    }

    template <typename T>
    [[nodiscard]] const ComponentPool<T>& Pool() const {
        return const_cast<Registry*>(this)->GetOrCreatePool<T>();
    }

    [[nodiscard]] std::size_t EntityCount() const noexcept { return alive_.size(); }

    void Clear() {
        pools_.clear();
        alive_.clear();
        nextId_ = 1;
    }

private:
    template <typename T>
    static u32 TypeId() noexcept {
        static const u32 id = nextTypeId_++;
        return id;
    }

    template <typename T>
    ComponentPool<T>& GetOrCreatePool() {
        const u32 tid = TypeId<T>();
        auto it = pools_.find(tid);
        if (it == pools_.end()) {
            auto ptr = std::make_unique<ComponentPool<T>>();
            auto* raw = ptr.get();
            pools_.emplace(tid, std::move(ptr));
            return *raw;
        }
        return *static_cast<ComponentPool<T>*>(it->second.get());
    }

    EntityId nextId_ = 1;
    std::vector<EntityId> alive_;
    std::unordered_map<u32, std::unique_ptr<IPool>> pools_;
    static inline u32 nextTypeId_ = 1;
};

} // namespace nova
