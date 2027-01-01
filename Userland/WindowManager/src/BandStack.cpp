/*
Copyright (©) 2026-2027  Frosty515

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

#include "BandStack.hpp"

#include <algorithm>

#include "Window.hpp"

namespace WM {
    void BandStack::Add(WindowObj* win, Band b) {
        if (Contains(win))
            Remove(win);
        win->shown.band = b;
        m_windows[static_cast<size_t>(b)].push_back(win);
    }

    void BandStack::Remove(WindowObj* win) {
        auto& own = m_windows[static_cast<size_t>(win->shown.band)];
        auto it = std::find(own.begin(), own.end(), win);
        if (it != own.end()) {
            own.erase(it);
            return;
        }
        for (auto& v : m_windows)
            v.erase(std::remove(v.begin(), v.end(), win), v.end());
    }

    bool BandStack::Raise(WindowObj* win) {
        if (!GetBandInfo(win->shown.band).raisable)
            return false;
        auto& v = m_windows[static_cast<size_t>(win->shown.band)];
        auto it = std::find(v.begin(), v.end(), win);
        if (it == v.end() || it + 1 == v.end())
            return false;
        std::rotate(it, it + 1, v.end());
        return true;
    }

    bool BandStack::Contains(const WindowObj* win) const {
        for (const auto& v : m_windows) {
            if (std::find(v.begin(), v.end(), win) != v.end())
                return true;
        }
        return false;
    }

    const std::vector<WindowObj*>& BandStack::Of(Band b) const {
        return m_windows[static_cast<size_t>(b)];
    }

}