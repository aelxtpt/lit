#pragma once

#include <cstddef>
#include <vector>

namespace lt
{

template <typename T> class RingBuffer
{
public:
    explicit RingBuffer(std::size_t capacity = 120) : capacity_(capacity) {}

    void push(T value)
    {
        if (capacity_ == 0)
        {
            return;
        }
        if (values_.size() < capacity_)
        {
            values_.push_back(std::move(value));
            return;
        }
        values_[head_] = std::move(value);
        head_ = (head_ + 1) % capacity_;
    }

    [[nodiscard]] std::vector<T> values() const
    {
        std::vector<T> out;
        out.reserve(values_.size());
        for (std::size_t i = 0; i < values_.size(); ++i)
        {
            auto const index = (head_ + i) % values_.size();
            out.push_back(values_[index]);
        }
        return out;
    }

    [[nodiscard]] std::size_t size() const { return values_.size(); }

    [[nodiscard]] bool empty() const { return values_.empty(); }

private:
    std::size_t capacity_ = 0;
    std::size_t head_ = 0;
    std::vector<T> values_;
};

} // namespace lt
