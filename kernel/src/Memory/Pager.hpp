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

#ifndef _VMM_PAGER_HPP
#define _VMM_PAGER_HPP

#include <stdint.h>

namespace VMM {
    struct MemoryObject;

    // physical memory backed pager, subclasses can expand it to be more
    class DefaultPager {
    public:
        DefaultPager();
        virtual ~DefaultPager();

        virtual void* AllocatePage(); // Allocate a physical page
        virtual bool GetPage(MemoryObject* obj, uint64_t offset, uint64_t* outPhys, bool write); // obj is assumed to already be locked
        virtual void FreePage(void* page); // Free a physical page

        virtual void OnAttach(void* pagerData);
        virtual void OnDetach(void* pagerData);

    };

    extern DefaultPager* g_defaultPager;
}

#endif /* _VMM_PAGER_HPP */