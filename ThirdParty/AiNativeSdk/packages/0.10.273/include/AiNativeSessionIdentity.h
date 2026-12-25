#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Publisher-owned, engine-neutral ownership. Numeric entity IDs are never
// sufficient. History stores opaque tokens, not serializable project metadata.
class AiNativeSessionIdentityLedger {
public:
    struct Entity {
        uint32_t id = 0;
        uint32_t generation = 0;
        bool operator==(const Entity& other) const {
            return id == other.id && generation == other.generation;
        }
    };
    struct Entry {
        uint64_t token = 0;
        std::string sessionId;
        std::string partId;
        Entity entity;
        uint64_t revision = 1;
    };

    uint64_t Register(const std::string& session, const std::string& part, Entity entity) {
        if (session.empty() || entity.id == 0 || FindEntity(entity)) return 0;
        for (const auto& item : entries_) {
            if (!part.empty() && item.second.sessionId == session && item.second.partId == part) return 0;
        }
        const uint64_t token = ++nextToken_;
        entries_.emplace(token, Entry{token, session, part, entity, 1});
        return token;
    }
    const Entry* Find(uint64_t token) const {
        const auto found = entries_.find(token);
        return found == entries_.end() ? nullptr : &found->second;
    }
    const Entry* FindEntity(Entity entity) const {
        for (const auto& item : entries_) if (item.second.entity == entity) return &item.second;
        return nullptr;
    }
    // Caller must first destroy/invalidate the old engine entity. This method
    // cannot revive a retired token or bind two logical parts to one entity.
    bool Rebind(uint64_t token, Entity entity, bool previousEntityAlive) {
        auto found = entries_.find(token);
        if (found == entries_.end() || previousEntityAlive || entity.id == 0 || FindEntity(entity)) return false;
        found->second.entity = entity;
        ++found->second.revision;
        return true;
    }
    bool Matches(uint64_t token, Entity entity, uint64_t revision) const {
        const auto* entry = Find(token);
        return entry && entry->entity == entity && entry->revision == revision;
    }
    std::vector<Entry> Session(const std::string& session) const {
        std::vector<Entry> result;
        for (const auto& item : entries_) if (item.second.sessionId == session) result.push_back(item.second);
        return result;
    }
    void Retire(uint64_t token) { entries_.erase(token); }
    void RetireSession(const std::string& session) {
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.sessionId == session) it = entries_.erase(it);
            else ++it;
        }
    }
private:
    uint64_t nextToken_ = 0; // Never reset while old history may exist.
    std::map<uint64_t, Entry> entries_;
};
