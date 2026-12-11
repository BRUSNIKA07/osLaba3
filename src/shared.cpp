
#include "shared.h"

#include <cstdio>
#include <cstring>
#include <cerrno>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace
{
    constexpr uint32_t MAGIC = 0x4C414233;

    const char* SHM_NAME = "Local\\lab3_shm";
    const char* MUTEX_NAME = "Local\\lab3_sem";

    SharedData* data_ptr = nullptr;

    HANDLE mapping_handle = nullptr;
    HANDLE mutex_handle = nullptr;
}

bool shared_open(const char* name)
{
    (void)name;

    // Создаём именованный mutex.
    mutex_handle = CreateMutexA(
        nullptr,
        FALSE,
        MUTEX_NAME
    );

    if (mutex_handle == nullptr)
        return false;

    // Создаём общую память.
    mapping_handle = CreateFileMappingA(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        sizeof(SharedData),
        SHM_NAME
    );

    if (mapping_handle == nullptr)
    {
        CloseHandle(mutex_handle);
        mutex_handle = nullptr;
        return false;
    }

    // Подключаем общую память к адресному пространству.
    void* memory = MapViewOfFile(
        mapping_handle,
        FILE_MAP_ALL_ACCESS,
        0,
        0,
        sizeof(SharedData)
    );

    if (memory == nullptr)
    {
        CloseHandle(mapping_handle);
        CloseHandle(mutex_handle);

        mapping_handle = nullptr;
        mutex_handle = nullptr;

        return false;
    }

    data_ptr = static_cast<SharedData*>(memory);

    // Инициализируем и изменяем данные под mutex.
    shared_lock();

    if (data_ptr->magic != MAGIC)
    {
        std::memset(data_ptr, 0, sizeof(SharedData));
        data_ptr->magic = MAGIC;
    }

    data_ptr->attached++;

    shared_unlock();

    return true;
}

void shared_lock()
{
    if (mutex_handle != nullptr)
    {
        DWORD result = WaitForSingleObject(
            mutex_handle,
            INFINITE
        );

        // WAIT_ABANDONED тоже означает, что mutex получен.
        (void)result;
    }
}

void shared_unlock()
{
    if (mutex_handle != nullptr)
        ReleaseMutex(mutex_handle);
}

SharedData* shared_data()
{
    return data_ptr;
}

void shared_close()
{
    if (data_ptr == nullptr)
        return;

    shared_lock();

    if (data_ptr->attached > 0)
        data_ptr->attached--;

    shared_unlock();

    // Отключаем отображение общей памяти.
    UnmapViewOfFile(data_ptr);
    data_ptr = nullptr;

    // Закрываем дескрипторы.
    // Когда последний процесс закроет их,
    // Windows автоматически освободит объекты.
    if (mapping_handle != nullptr)
    {
        CloseHandle(mapping_handle);
        mapping_handle = nullptr;
    }

    if (mutex_handle != nullptr)
    {
        CloseHandle(mutex_handle);
        mutex_handle = nullptr;
    }
}

#else

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <semaphore.h>
#include <unistd.h>

namespace
{
    constexpr uint32_t MAGIC = 0x4C414233;

    const char* SHM_NAME = "/lab3_shm";
    const char* SEM_NAME = "/lab3_sem";

    SharedData* data_ptr = nullptr;
    sem_t* semaphore = SEM_FAILED;
}

bool shared_open(const char* name)
{
    (void)name;

    semaphore = sem_open(
        SEM_NAME,
        O_CREAT,
        0600,
        1
    );

    if (semaphore == SEM_FAILED)
        return false;

    if (sem_wait(semaphore) != 0)
    {
        sem_close(semaphore);
        semaphore = SEM_FAILED;
        return false;
    }

    int fd = shm_open(
        SHM_NAME,
        O_CREAT | O_RDWR,
        0600
    );

    if (fd < 0)
    {
        sem_post(semaphore);
        sem_close(semaphore);
        semaphore = SEM_FAILED;
        return false;
    }

    if (ftruncate(fd, sizeof(SharedData)) != 0)
    {
        close(fd);
        sem_post(semaphore);
        sem_close(semaphore);
        semaphore = SEM_FAILED;
        return false;
    }

    void* memory = mmap(
        nullptr,
        sizeof(SharedData),
        PROT_READ | PROT_WRITE,
        MAP_SHARED,
        fd,
        0
    );

    close(fd);

    if (memory == MAP_FAILED)
    {
        sem_post(semaphore);
        sem_close(semaphore);
        semaphore = SEM_FAILED;
        return false;
    }

    data_ptr = static_cast<SharedData*>(memory);

    if (data_ptr->magic != MAGIC)
    {
        std::memset(data_ptr, 0, sizeof(SharedData));
        data_ptr->magic = MAGIC;
    }

    data_ptr->attached++;

    sem_post(semaphore);

    return true;
}

void shared_lock()
{
    if (semaphore == SEM_FAILED)
        return;

    while (sem_wait(semaphore) != 0)
    {
        if (errno != EINTR)
            return;
    }
}

void shared_unlock()
{
    if (semaphore != SEM_FAILED)
        sem_post(semaphore);
}

SharedData* shared_data()
{
    return data_ptr;
}

void shared_close()
{
    if (data_ptr == nullptr)
        return;

    shared_lock();

    data_ptr->attached--;

    if (data_ptr->attached <= 0)
    {
        shm_unlink(SHM_NAME);
    }

    shared_unlock();

    munmap(data_ptr, sizeof(SharedData));
    data_ptr = nullptr;

    if (semaphore != SEM_FAILED)
    {
        sem_close(semaphore);
        semaphore = SEM_FAILED;
    }
}

#endif
