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

#ifndef _KLIB_INTRUSIVE_LIST_HPP
#define _KLIB_INTRUSIVE_LIST_HPP

struct ListNode {
    ListNode* prev;
    ListNode* next;
};

struct IntrusiveList {
    ListNode* head = nullptr;

    void PushFront(ListNode* n) {
        n->prev = nullptr;
        n->next = head;
        if (head != nullptr)
            head->prev = n;
        head = n;
    }

    void Remove(ListNode* n) {
        if (n->prev != nullptr)
            n->prev->next = n->next;
        else
            head = n->next;
        if (n->next != nullptr)
            n->next->prev = n->prev;
        n->prev = nullptr;
        n->next = nullptr;
    }

    bool Empty() const { return head == nullptr; }
};

#endif /* _KLIB_INTRUSIVE_LIST_HPP */