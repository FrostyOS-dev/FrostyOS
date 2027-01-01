# Copyright (©) 2026-2027  Frosty515

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

set(window_manager_sources
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Backends/FrostyOS/FrostyOSInputBackend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Backends/FrostyOS/FrostyOSVideoBackend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Backends/VideoBackend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/BandStack.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Init.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/InputConfig.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/InputManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Keymap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Keys.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/LayerArranger.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PixelFormat.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PoolAccess.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Region.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Renderer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Seat.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Server.cpp
)

frostyos_program(WindowManager SOURCES ${window_manager_sources} LIBS WM)
