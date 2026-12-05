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

#ifndef _VMM_PAGE_INDEX_HPP
#define _VMM_PAGE_INDEX_HPP

#include <stdint.h>
#include <Function.hpp>

namespace VMM {

    struct PageIndexNode;

    class PageIndex {
    public:
        enum class Result {
            Ok,
            Exists,
            NoMem
        };

        PageIndex();
        ~PageIndex();

        PageIndex(const PageIndex&) = delete;
        PageIndex& operator=(const PageIndex&) = delete;

        uint64_t Get(uint64_t offset);
        Result Insert(uint64_t offset, uint64_t value);
        Result Replace(uint64_t offset, uint64_t value, uint64_t* old = nullptr);
        uint64_t Remove(uint64_t offset);

        bool FindGE(uint64_t offset, uint64_t* foundOffset, uint64_t* value);

        void ForEachFrom(FunctionRef<bool (uint64_t offset, uint64_t value)> cb, uint64_t startOffset);
        void ForEach(FunctionRef<bool (uint64_t offset, uint64_t value)> cb);

        void Drain(FunctionRef<void (uint64_t offset, uint64_t value)> cb);

        bool IsEmpty() const;

        static bool InitCache();

    private:
        Result Set(uint64_t offset, uint64_t value, bool allowReplace, uint64_t* old);

        PageIndexNode* m_root;
        unsigned m_height;
    };
}

#endif /* _VMM_PAGE_INDEX_HPP */