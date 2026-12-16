/*
Copyright (©) 2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef _REF_HPP
#define _REF_HPP

// Instrusive reference to any type providing Retain() and Release()
template <typename T>
class Ref {
public:
    Ref() : m_ptr(nullptr) {}
    Ref(decltype(nullptr) ) : m_ptr(nullptr) {}
    explicit Ref(T* ptr) : m_ptr(ptr) {
        if (m_ptr != nullptr)
            m_ptr->Retain();
    }
    Ref(const Ref& other) : m_ptr(other.m_ptr) {
        if (m_ptr != nullptr)
            m_ptr->Retain();
    }
    Ref(Ref&& other) : m_ptr(other.m_ptr) {
        other.m_ptr = nullptr;
    }
    ~Ref() {
        Reset();
    }

    Ref& operator=(const Ref& other) {
        T* old = m_ptr;
        m_ptr = other.m_ptr;
        if (m_ptr != nullptr)
            m_ptr->Retain();
        if (old != nullptr)
            old->Release();
        return *this;
    }

    Ref& operator=(Ref&& other) {
        if (this != &other) {
            T* old = m_ptr;
            m_ptr = other.m_ptr;
            other.m_ptr = nullptr;
            if (old != nullptr)
                old->Release();
        }
        return *this;
    }

    static Ref Adopt(T* ptr) {
        Ref r;
        r.m_ptr = ptr;
        return r;
    }

    T* Leak() {
        T* p = m_ptr;
        m_ptr = nullptr;
        return p;
    }

    void Reset() {
        T* p = m_ptr;
        m_ptr = nullptr;
        if (p != nullptr)
            p->Release();
    }

    T* Get() const { return m_ptr; }
    T* operator->() const { return m_ptr; }
    T& operator*() const { return *m_ptr; }
    explicit operator bool() const { return m_ptr != nullptr; }
    
private:
    T* m_ptr;
};

#endif /* _REF_HPP */