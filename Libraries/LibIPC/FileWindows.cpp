/*
 * Copyright (c) 2025, stasoid <stasoid@yahoo.com>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibCore/File.h>
#include <LibCore/System.h>
#include <LibIPC/Decoder.h>
#include <LibIPC/File.h>
#include <LibIPC/HandleType.h>

#include <AK/ByteReader.h>
#include <AK/Windows.h>

namespace IPC {

File File::adopt_file(NonnullOwnPtr<Core::File> file)
{
    return File(file->leak_fd());
}

File File::adopt_fd(int fd)
{
    return File(fd);
}

ErrorOr<File> File::clone_fd(int fd)
{
    int new_fd = TRY(Core::System::dup(fd));
    return File(new_fd);
}

File::File(int fd)
    : m_fd(fd)
{
}

File::File(File&& other)
    : m_fd(exchange(other.m_fd, -1))
    , m_keep_open(exchange(other.m_keep_open, false))
{
}

File& File::operator=(File&& other)
{
    if (this != &other) {
        m_fd = exchange(other.m_fd, -1);
        m_keep_open = exchange(other.m_keep_open, false);
    }
    return *this;
}

File::~File()
{
    if (m_fd != -1 && !m_keep_open)
        (void)Core::System::close(m_fd);
}

// FIXME: IPC::Files transferred over the wire always set O_CLOEXEC during decoding. Perhaps we should add an option to
//        allow the receiver to decide whether to make it O_CLOEXEC or not. Or an attribute in the .ipc file?
ErrorOr<void> File::clear_close_on_exec()
{
#if defined(AK_OS_WIN95)
    // Windows 95 has no inheritable sockets (KB Q150523): hand the child an inheritable duplicate and
    // keep that duplicate open in the parent for as long as the child uses it.
    m_fd = TRY(Core::System::duplicate_handle_for_child(m_fd));
    m_keep_open = true;
    return {};
#else
    return Core::System::set_close_on_exec(m_fd, false);
#endif
}

template<>
ErrorOr<File> decode(Decoder& decoder)
{
    // A TransferDataEncoder carries its handle-carrying payload (e.g. a transferred MessagePort socket) as a byte
    // blob that still contains the sender's own handle value; the handles that were duplicated for this process
    // travel in the separate file list which TransferDataDecoder puts in the decoder's file queue. Prefer those
    // when present, mirroring the POSIX implementation where IPC::File always comes from the file queue.
    if (!decoder.files().is_empty()) {
        auto file = TRY(decoder.files().try_dequeue());
        return file;
    }

    auto handle_type = TRY(decoder.decode<HandleType>());
    int handle = -1;
    if (handle_type == HandleType::Generic) {
        TRY(decoder.decode_into(handle));
    } else if (handle_type == HandleType::Socket) {
        WSAPROTOCOL_INFOW pi = {};
        TRY(decoder.decode_into({ reinterpret_cast<u8*>(&pi), sizeof(pi) }));
#if defined(AK_OS_WIN95)
        // Winsock 1.1: the sender copied the socket handle into our handle table with
        // DuplicateHandle() (KB Q150523) and stored the handle value as we see it at the start of
        // the WSAPROTOCOL_INFO-sized blob.
        ByteReader::load(reinterpret_cast<u8 const*>(&pi), handle);
        Core::System::register_socket(handle);
#else
        handle = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, &pi, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
        if (handle == -1)
            return Error::from_windows_error();
#endif
    } else {
        return Error::from_string_literal("Invalid handle type");
    }
    return File::adopt_fd(handle);
}

}
