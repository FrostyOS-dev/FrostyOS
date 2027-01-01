/*
Copyright (©) 2022-2027  Frosty515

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

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <util.h>

#include <TTY/TTY.hpp>

namespace {
    TTYStream FDToTTYStream(fd_t file) {
        switch (file) {
        case stdin:
            return TTYStream::IN;
        case stdout:
        case stderr:
            return TTYStream::OUT;
        case stddebug:
            return TTYStream::DEBUG;
        default:
            return TTYStream::INVALID;
        }
    }

    int64_t internal_read(fd_t file, void* data, size_t size) {
        if (g_CurrentTTY != nullptr) {
            int rc = g_CurrentTTY->Read(static_cast<char*>(data), size);
            if (rc < 0)
                return rc;
            return 0;
        }
        return -ENOSYS;
    }

    int64_t internal_write(fd_t file, const void* data, size_t size) {
        if (g_CurrentTTY != nullptr) {
            int rc = 0;
            if (file == stddebug)
                rc = g_CurrentTTY->WriteDebug(static_cast<const char*>(data), size);
            else
                rc = g_CurrentTTY->Write(static_cast<const char*>(data), size);
            if (rc < 0)
                return rc;
            return 0;
        }
        return -ENOSYS;
    }

    void internal_flush_output(const fd_t file) {
        if (g_CurrentTTY != nullptr)
            g_CurrentTTY->FlushOutput();
    }

    void internal_lock(const fd_t file) {
        if (g_CurrentTTY != nullptr) {
            TTYStream stream = FDToTTYStream(file);
            if (stream != TTYStream::INVALID)
                g_CurrentTTY->Lock(stream);
        }
    }

    void internal_unlock(const fd_t file) {
        if (g_CurrentTTY != nullptr) {
            TTYStream stream = FDToTTYStream(file);
            if (stream != TTYStream::INVALID)
                g_CurrentTTY->Unlock(stream);
        }
    }

    void internal_fputc(const fd_t file, const char c, bool flush, bool lock) {
        if (lock)
            internal_lock(file);
        internal_write(file, &c, 1);
        if (flush)
            internal_flush_output(file);
        if (lock)
            internal_unlock(file);
    }

    void internal_fputs(const fd_t file, const char* str, bool flush, bool lock) {
        if (lock)
            internal_lock(file);
        internal_write(file, str, strlen(str));
        if (flush)
            internal_flush_output(file);
        if (lock)
            internal_unlock(file);
    }

    enum class PRINTF_MODES {
        NORMAL,
        FLAGS,
        WIDTH,
        PREC,
        LEN,
        SPEC
    };

    enum class PRINTF_LENGTH {
        L_CHAR,
        L_SHORT,
        L_NORMAL,
        L_LONG,
        L_LONG_LONG,
        L_INTMAX,
        L_SIZET,
        L_PTRDIFFT,
        L_LDOUB
    };

    const char g_hexCharsLOWER[] = "0123456789abcdef";
    const char g_hexCharsUPPER[] = "0123456789ABCDEF";

    int printf_uint(FunctionRef<void(char c)> writeChar, int min_length, int min_digits, uint64_t num, int radix, bool padding_type, bool padding_orientation /*true for right, false for left*/, bool uppercase) {
        char buffer[64] = {0}; // max size of a valid integer. Supports a full 64-bit integer in base-2
        int64_t pos = 0;
        int chars_printed = 0;

        if (num == 0) {
            if (min_length > 1) {
                if (padding_orientation) {
                    for (int i = 0; i < min_digits; i++) {
                        writeChar('0');
                        min_length--;
                        chars_printed++;
                    }
                    if (min_digits != 0) {
                        writeChar('0');
                        chars_printed++;
                        min_digits--;
                        min_length--;
                    }
                    for (int i = 0; i < min_length; i++) {
                        if (padding_type)
                            writeChar('0');
                        else
                            writeChar(' ');
                        chars_printed++;
                    }
                } else {
                    bool print_zero = false;
                    if (min_digits != 0) {
                        print_zero = true;
                        min_digits--;
                        min_length--;
                    }
                    for (int i = 0; i < min_length; i++) {
                        if (padding_type || min_digits > 0) {
                            writeChar('0');
                            min_digits--;
                        } else
                            writeChar(' ');
                        chars_printed++;
                    }
                    if (print_zero) {
                        writeChar('0');
                        chars_printed++;
                    }
                }
            } else {
                if (min_digits != 0) {
                    writeChar('0');
                    chars_printed++;
                    min_digits--;
                    min_length--;
                }
            }
            return chars_printed;
        }

        do {
            uint64_t rem = num % radix;
            num /= radix;
            if (uppercase)
                buffer[pos++] = g_hexCharsUPPER[rem];
            else
                buffer[pos++] = g_hexCharsLOWER[rem];
        } while (num > 0);

        if (min_length > pos) {
            if (padding_orientation) {
                min_length -= pos;
                min_digits -= pos;
                for (int i = 0; i < min_digits; i++) {
                    writeChar('0');
                    min_length--;
                    chars_printed++;
                }
                for (pos--; pos >= 0; pos--) {
                    writeChar(buffer[pos]);
                    chars_printed++;
                }
                for (int i = 0; i < min_length; i++) {
                    if (padding_type)
                        writeChar('0');
                    else
                        writeChar(' ');
                    chars_printed++;
                }
            } else {
                min_length -= pos;
                min_digits -= pos;
                for (int i = 0; i < min_length; i++) {
                    if (padding_type || min_digits > 0) {
                        writeChar('0');
                        min_digits--;
                    } else
                        writeChar(' ');
                    chars_printed++;
                }
                for (pos--; pos >= 0; pos--) {
                    writeChar(buffer[pos]);
                    chars_printed++;
                }
            }
        } else {
            pos--;
            for (; pos >= 0; pos--) {
                writeChar(buffer[pos]);
                chars_printed++;
            }
        }
        return chars_printed;
    }

    int printf_int(FunctionRef<void(char c)> writeChar, int64_t num, bool force_sign, bool pad_sign, int min_length, int min_digits, int radix, bool padding_type, bool padding_orientation /*true for right, false for left*/, bool uppercase) {
        int chars_printed = 0;
        if (num < 0) {
            writeChar('-');
            chars_printed++;
            min_length--;
            num *= -1;
        } else if (force_sign) {
            writeChar('+');
            chars_printed++;
            min_length--;
        } else if (pad_sign) {
            writeChar(' ');
            chars_printed++;
            min_length--;
        }
        return printf_uint(writeChar, min_length, min_digits, num, radix, padding_type, padding_orientation, uppercase) + chars_printed;
    }

    int internal_printf(FunctionRef<void(char c)> writeChar, const char* format, va_list args) {
        int mode = (int)PRINTF_MODES::NORMAL;
        int radix = 10;
        int len = (int)PRINTF_LENGTH::L_NORMAL;
        bool sign = false;
        bool left_justify = false;
        bool force_sign = false;
        bool add_blank = false;
        bool flags_extra = false;
        bool zero_pad = false;
        bool gotoNextChar = false;
        bool number = false;
        bool upper = false;
        bool floating = false;
        bool use_shortest = false;
        bool scientific = false;
        int symbols_printed = 0;
        uint64_t i = 0;
        char c = format[i];
        int width = 0;
        int precision = -1;

        while (c != 0) {
            switch (mode) {
            case (int)PRINTF_MODES::NORMAL:
                switch (c) {
                case '%':
                    mode = (int)PRINTF_MODES::FLAGS;
                    gotoNextChar = true;
                    break;
                default:
                    writeChar(c);
                    gotoNextChar = true;
                    symbols_printed++;
                    break;
                }
                break;
            case (int)PRINTF_MODES::FLAGS:
                switch (c) {
                case '-':
                    left_justify = true;
                    gotoNextChar = true;
                    break;
                case '+':
                    force_sign = true;
                    gotoNextChar = true;
                    break;
                case ' ':
                    add_blank = true;
                    gotoNextChar = true;
                    break;
                case '#':
                    flags_extra = true;
                    gotoNextChar = true;
                    break;
                case '0':
                    zero_pad = true;
                    gotoNextChar = true;
                    break;
                default:
                    gotoNextChar = false;
                    mode = (int)PRINTF_MODES::WIDTH;
                    break;
                }
                break;
            case (int)PRINTF_MODES::WIDTH:
                if (c == '*') {
                    width = va_arg(args, int);
                    mode = (int)PRINTF_MODES::LEN;
                    gotoNextChar = true;
                    break;
                } else if (c >= '0' && c <= '9') {
                    width *= 10;
                    width += c - '0';
                    gotoNextChar = true;
                    break;
                } else {
                    mode = (int)PRINTF_MODES::LEN;
                    gotoNextChar = false;
                    break;
                }
            case (int)PRINTF_MODES::PREC:
                if (c == '*') {
                    precision = va_arg(args, int);
                    mode = (int)PRINTF_MODES::LEN;
                    gotoNextChar = true;
                    break;
                } else if (c >= '0' && c <= '9') {
                    precision *= 10;
                    precision += c - '0';
                    gotoNextChar = true;
                    break;
                } else {
                    mode = (int)PRINTF_MODES::LEN;
                    gotoNextChar = false;
                    break;
                }
            case (int)PRINTF_MODES::LEN:
                switch (c) {
                case '.':
                    if (precision == -1) { // prevent against invalid position of precision
                        mode = (int)PRINTF_MODES::PREC;
                        gotoNextChar = true;
                        precision = 0;
                        break;
                    }
                    assert(false);
                    break;
                case 'h':
                    if (len == (int)PRINTF_LENGTH::L_SHORT)
                        len = (int)PRINTF_LENGTH::L_CHAR;
                    else
                        len = (int)PRINTF_LENGTH::L_SHORT;
                    gotoNextChar = true;
                    break;
                case 'l':
                    if (len == (int)PRINTF_LENGTH::L_LONG)
                        len = (int)PRINTF_LENGTH::L_LONG_LONG;
                    else
                        len = (int)PRINTF_LENGTH::L_LONG;
                    gotoNextChar = true;
                    break;
                case 'j':
                    len = (int)PRINTF_LENGTH::L_INTMAX;
                    gotoNextChar = true;
                    break;
                case 'z':
                    len = (int)PRINTF_LENGTH::L_SIZET;
                    gotoNextChar = true;
                    break;
                case 't':
                    len = (int)PRINTF_LENGTH::L_PTRDIFFT;
                    gotoNextChar = true;
                    break;
                case 'L':
                    len = (int)PRINTF_LENGTH::L_LDOUB;
                    gotoNextChar = true;
                    break;
                default:
                    mode = (int)PRINTF_MODES::SPEC;
                    gotoNextChar = false;
                    break;
                }
                break;
            case (int)PRINTF_MODES::SPEC:
                switch (c) {
                case 'd': // signed decimal
                case 'i':
                    radix = 10;
                    number = true;
                    sign = true;
                    floating = false;
                    break;
                case 'u': // unsigned decimal
                    radix = 10;
                    number = true;
                    sign = false;
                    floating = false;
                    break;
                case 'o': // unsigned octal
                    radix = 8;
                    number = true;
                    sign = false;
                    floating = false;
                    break;
                case 'p': // pointer address
                    len = (int)PRINTF_LENGTH::L_LONG;
                    radix = 16;
                    number = true;
                    sign = false;
                    upper = false;
                    floating = false;
                    break;
                case 'x': // unsigned hex (lowercase)
                    radix = 16;
                    number = true;
                    sign = false;
                    upper = false;
                    floating = false;
                    break;
                case 'X': // unsigned hex (uppercase)
                    radix = 16;
                    number = true;
                    sign = false;
                    upper = true;
                    floating = false;
                    break;
                case 'f': // decimal floating point (lowercase)
                    radix = 10;
                    number = true;
                    sign = true;
                    upper = false;
                    floating = true;
                    break;
                case 'F': // decimal floating point (uppercase)
                    radix = 10;
                    number = true;
                    sign = true;
                    upper = true;
                    floating = true;
                    break;
                case 'e': // scientific notation (lowercase)
                    radix = 10;
                    number = true;
                    sign = true;
                    floating = true;
                    upper = false;
                    scientific = true;
                    break;
                case 'E': // scientific notation (uppercase)
                    radix = 10;
                    number = true;
                    sign = true;
                    floating = true;
                    upper = true;
                    scientific = true;
                    break;
                case 'g': // choose 'f' or 'e', whatever is shorter
                    radix = 10;
                    number = true;
                    floating = true;
                    upper = false;
                    use_shortest = true;
                    sign = true;
                    break;
                case 'G': // choose 'F' or 'E', whatever is shorter
                    radix = 10;
                    number = true;
                    floating = true;
                    upper = true;
                    use_shortest = true;
                    sign = true;
                    break;
                case 'a': // Hex floating point (lowercase)
                    radix = 16;
                    upper = false;
                    floating = true;
                    sign = true;
                    number = true;
                    break;
                case 'A': // Hex floating point (uppercase)
                    radix = 16;
                    upper = true;
                    floating = true;
                    sign = true;
                    number = true;
                    break;
                case 'c': // character
                    writeChar(va_arg(args, int /* char is promoted to int */));
                    symbols_printed++;
                    break;
                case 's': { // string.
                    const char* str = va_arg(args, const char*);
                    uint64_t j = 0;
                    char c2 = str[j];
                    while (c2 != 0) {
                        if (precision > 0 && j >= (unsigned int)precision)
                            break;
                        writeChar(c2);
                        symbols_printed++;
                        j++;
                        c2 = str[j];
                        width--;
                    }
                    for (int j = 0; j < width; j++) {
                        writeChar(' ');
                        symbols_printed++;
                    }
                    break;
                }
                case 'n': // send symbols_printed to va_arg
                    switch (len) {
                    case (int)PRINTF_LENGTH::L_CHAR:
                        *(va_arg(args, signed char*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_SHORT:
                        *(va_arg(args, signed short int*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_LONG:
                        *(va_arg(args, signed long int*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_LONG_LONG:
                        *(va_arg(args, signed long long int*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_INTMAX:
                        *(va_arg(args, intmax_t*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_SIZET:
                        *(va_arg(args, size_t*)) = symbols_printed;
                        break;
                    case (int)PRINTF_LENGTH::L_PTRDIFFT:
                        *(va_arg(args, ptrdiff_t*)) = symbols_printed;
                        break;
                    default:
                        *(va_arg(args, signed int*)) = symbols_printed;
                        break;
                    }
                    break;
                case '%': // print a '%'
                    writeChar('%');
                    symbols_printed++;
                    break;
                default: // ignore invalid spec
                    break;
                }

                if (flags_extra) {
                    switch (radix) {
                    case 16:
                        writeChar('0');
                        writeChar(upper ? 'X' : 'x');
                        symbols_printed += 2;
                        width -= 2;
                        if (width < 0)
                            width = 0;
                        break;
                    case 8:
                        writeChar('0');
                        symbols_printed++;
                        width--;
                        if (width < 0)
                            width = 0;
                        break;
                    default:
                        break;
                    }
                }

                // actually do the printing
                if (number) {
                    if (floating) {
                        (void)use_shortest;
                        (void)scientific;
                        assert(false);
                    } else {
                        if (sign) {
                            int64_t num = 0;
                            switch (len) {
                            case (int)PRINTF_LENGTH::L_CHAR:
                            case (int)PRINTF_LENGTH::L_SHORT:
                                num = va_arg(args, signed int);
                                break;
                            case (int)PRINTF_LENGTH::L_LONG:
                                num = va_arg(args, signed long int);
                                break;
                            case (int)PRINTF_LENGTH::L_LONG_LONG:
                                num = va_arg(args, signed long long int);
                                break;
                            case (int)PRINTF_LENGTH::L_INTMAX:
                                num = va_arg(args, intmax_t);
                                break;
                            case (int)PRINTF_LENGTH::L_SIZET:
                                num = va_arg(args, size_t);
                                break;
                            case (int)PRINTF_LENGTH::L_PTRDIFFT:
                                num = va_arg(args, ptrdiff_t);
                                break;
                            default:
                                num = va_arg(args, signed int);
                                break;
                            }
                            symbols_printed += printf_int(writeChar, num, force_sign, add_blank, MAX(width, precision), precision, radix, zero_pad, left_justify, upper);
                        } else {
                            uint64_t num = 0;
                            switch (len) {
                            case (int)PRINTF_LENGTH::L_CHAR:
                            case (int)PRINTF_LENGTH::L_SHORT:
                                num = va_arg(args, unsigned int);
                                break;
                            case (int)PRINTF_LENGTH::L_LONG:
                                num = va_arg(args, unsigned long int);
                                break;
                            case (int)PRINTF_LENGTH::L_LONG_LONG:
                                num = va_arg(args, unsigned long long int);
                                break;
                            case (int)PRINTF_LENGTH::L_INTMAX:
                                num = va_arg(args, uintmax_t);
                                break;
                            case (int)PRINTF_LENGTH::L_SIZET:
                                num = va_arg(args, size_t);
                                break;
                            case (int)PRINTF_LENGTH::L_PTRDIFFT:
                                num = va_arg(args, ptrdiff_t);
                                break;
                            default:
                                num = va_arg(args, unsigned int);
                                break;
                            }
                            symbols_printed += printf_uint(writeChar, MAX(width, precision), precision, num, radix, zero_pad, left_justify, upper);
                        }
                    }
                }

                mode = (int)PRINTF_MODES::NORMAL;
                radix = 10;
                len = (int)PRINTF_LENGTH::L_NORMAL;
                sign = false;
                left_justify = false;
                force_sign = false;
                add_blank = false;
                flags_extra = false;
                zero_pad = false;
                number = false;
                upper = false;
                floating = false;
                use_shortest = false;
                scientific = false;
                width = 0;
                precision = -1;
                gotoNextChar = true;
                break;
            default:
                return -1; // invalid mode
            }
            if (gotoNextChar) {
                i++;
                c = format[i];
            }
        }

        return symbols_printed;
    }
}

extern "C" {

int getc() {
    int c = EOF;
    long rc = internal_read(stdin, &c, 1);
    return rc == EOF ? EOF : c;
}

int fgetc(const fd_t file) {
    int c = EOF;
    long rc = internal_read(file, &c, 1);
    return rc == EOF ? EOF : c;
}

void putc(const char c) {
    internal_fputc(stdout, c, true, true);
}

void puts(const char* str) {
    internal_fputs(stdout, str, true, true);
}

void dbgputc(const char c) {
    internal_write(stddebug, &c, 1);
}

void dbgputs(const char* str) {
    internal_write(stddebug, str, strlen(str));
}

void fputc(const fd_t file, const char c) {
    internal_fputc(file, c, true, true);
}

void fputs(const fd_t file, const char* str) {
    internal_fputs(file, str, true, true);
}

int vfprintf(fd_t file, const char* format, va_list args) {
    internal_lock(file);
    int rc = internal_printf([&](char c) {
        internal_fputc(file, c, false, false);
    }, format, args);
    internal_unlock(file);
    internal_flush_output(file);
    return rc;
}

int fprintf(const fd_t file, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int rc = vfprintf(file, format, args);
    va_end(args);
    return rc;
}

int printf(const char* format, ...) {
    va_list args;
    va_start(args, format);
    int rc = vfprintf(stdout, format, args);
    return rc;
}

int vprintf(const char* format, va_list args) {
    return vfprintf(stdout, format, args);
}

int dbgprintf(const char* format, ...) {
    va_list args;
    va_start(args, format);
    int rc = vfprintf(stddebug, format, args);
    va_end(args);
    return rc;
}

int dbgvprintf(const char* format, va_list args) {
    return vfprintf(stddebug, format, args);
}

int vsnprintf(char* buffer, size_t size, const char* format, va_list args) {
    size--; // for the null termination
    size_t currentSize = 0;
    int rc = internal_printf([&](char c) {
        if (currentSize >= size)
            return;
        buffer[currentSize++] = c;
    }, format, args);
    buffer[size] = '\0';
    return rc;
}

int vsprintf(char* s, const char* format, va_list args) {
    return vsnprintf(s, SIZE_MAX, format, args);
}

int sprintf(char* s, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int rc = vsnprintf(s, SIZE_MAX, format, args);
    va_end(args);
    return rc;
}

int snprintf(char* s, size_t n, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int rc = vsnprintf(s, n, format, args);
    va_end(args);
    return rc;
}

size_t fwrite(const void* ptr, const size_t size, const size_t count, const fd_t file) {
    uint8_t* out = (uint8_t*)ptr;

    size_t blocks_written = 0;
    for (uint64_t i = 0; i < count; i++) {
        if (internal_write(file, (void*)((uint64_t)out + (i * size)), size) > 0)
            blocks_written++;
        else
            break;
    }
    if (blocks_written > 0)
        internal_flush_output(file);

    return blocks_written;
}

size_t fread(void* ptr, const size_t size, const size_t count, const fd_t file) {
    size_t blocks_read = 0;
    for (uint64_t i = 0; i < count; i++) {
        if (internal_read(file, (void*)((uint64_t)ptr + (i * size)), size) > 0)
            blocks_read++;
        else
            break;
    }

    return blocks_read;
}

fd_t fopen(const char* file, const char* mode) {
    return -ENOSYS;
}

int fclose(const fd_t file) {
    return -ENOSYS;
}

int fseek(const fd_t file, long int offset, int origin) {
    return -ENOSYS;
}

void rewind(const fd_t file) {
}

} // extern "C"

void stdio_force_unlock() {
    if (g_CurrentTTY != nullptr)
        g_CurrentTTY->ForceUnlockAll();
}
