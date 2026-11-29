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

#ifndef _WM_BAND_STACK_HPP
#define _WM_BAND_STACK_HPP

#include <stddef.h>
#include <vector>

#include "Band.hpp"

namespace WM {

    struct WindowObj;

    class BandStack {
    public:

        void Add(WindowObj* win, Band b);
        void Remove(WindowObj* win);

        bool Raise(WindowObj* win);

        bool Contains(const WindowObj* win) const;
        const std::vector<WindowObj*>& Of(Band b) const;
        
        template <class F>
        void ForEachBottomUp(F f) const {
            for (size_t b = 0; b < BandCount; b++) {
                for (WindowObj* w : m_windows[b])
                    f(w);
            }
        }

        template <class F>
        WindowObj* FindTopDown(F pred) const {
            for (size_t b = BandCount; b-- > 0;) {
                for (auto it = m_windows[b].rbegin(); it != m_windows[b].rend(); ++it) {
                    if (pred(*it))
                        return *it;
                }
            }
            return nullptr;
        }

    private:
        std::vector<WindowObj*> m_windows[BandCount];
    };

}

#endif /* _WM_BAND_STACK_HPP */