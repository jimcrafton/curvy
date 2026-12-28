#pragma once

#include <cstddef>
#include <list>
#include <unordered_map>
#include <utility>

namespace curvy {

    // Keeps values by key up to `limit` bytes of them; past that the ones not asked for the longest go. One value alone may be over the limit.
    // Not safe to share between threads by itself.
    // @reflect ignore=true
    template <typename Key, typename Value, typename Hash = std::hash<Key>>
    class LruCache {
    public:
        explicit LruCache(std::size_t limit) : limit_(limit) {}

        // Null when it is not kept; stays valid until the next put.
        const Value* find(const Key& key) {
            const auto known = index_.find(key);
            if (known == index_.end()) {
                return nullptr;
            }
            entries_.splice(entries_.begin(), entries_, known->second);
            return &known->second->value;
        }

        void put(const Key& key, Value value, std::size_t bytes) {
            const auto known = index_.find(key);
            if (known != index_.end()) {
                bytes_ -= known->second->bytes;
                entries_.erase(known->second);
                index_.erase(known);
            }
            entries_.push_front(Entry{key, std::move(value), bytes});
            index_[key] = entries_.begin();
            bytes_ += bytes;
            while (bytes_ > limit_ && entries_.size() > 1) {
                bytes_ -= entries_.back().bytes;
                index_.erase(entries_.back().key);
                entries_.pop_back();
            }
        }

        void erase(const Key& key) {
            const auto known = index_.find(key);
            if (known != index_.end()) {
                bytes_ -= known->second->bytes;
                entries_.erase(known->second);
                index_.erase(known);
            }
        }

        // Past a smaller limit the oldest go with the next put.
        void setLimit(std::size_t limit) { limit_ = limit; }

        std::size_t size() const { return entries_.size(); }
        std::size_t bytes() const { return bytes_; }
        std::size_t limit() const { return limit_; }

    private:
        struct Entry {
            Key key;
            Value value;
            std::size_t bytes = 0;
        };
        std::list<Entry> entries_;   // the last asked for first
        std::unordered_map<Key, typename std::list<Entry>::iterator, Hash> index_;
        std::size_t limit_ = 0;
        std::size_t bytes_ = 0;
    };

}
