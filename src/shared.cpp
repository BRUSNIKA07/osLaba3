
#include "shared.h"

#include <cstdio>
#include <cstring>
#include <cerrno>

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
