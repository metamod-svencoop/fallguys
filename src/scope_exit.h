#pragma once

template <typename F>
class ScopeExit
{
public:
    explicit ScopeExit(F cleanup) noexcept : m_cleanup(cleanup) {}
    ScopeExit(const ScopeExit&)            = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;

    ~ScopeExit() { m_cleanup(); }

private:
    F m_cleanup;
};
