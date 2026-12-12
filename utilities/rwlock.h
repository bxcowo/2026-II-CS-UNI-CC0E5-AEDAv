#ifndef __RWLOCK_H__
#define __RWLOCK_H__

/**
 * @file rwlock.h
 * @brief Lock lectores/escritor con preferencia de escritores.
 * @ingroup concurrency
 */

#include <atomic>
#include <shared_mutex>

/**
 * @defgroup concurrency Concurrencia
 * @brief Sincronizacion compartida por los arboles paginados y el grafo.
 */

/**
 * @brief `std::shared_mutex` que da preferencia a los escritores que esperan.
 * @ingroup concurrency
 *
 * El `std::shared_mutex` de glibc favorece a los lectores: si siempre hay
 * algun lector activo, un escritor puede esperar indefinidamente (inanicion).
 * Esta clase lo evita. El escritor anuncia que espera en @c m_writersWaiting y
 * los lectores **nuevos** aguardan (con `atomic::wait`, sin espera activa) a que
 * ese escritor tome el lock antes de pedir el suyo.
 *
 * Cumple los requisitos *SharedLockable* de la biblioteca estandar, asi que se
 * usa con `std::shared_lock`, `std::unique_lock` y `std::scoped_lock`.
 *
 * @warning No es recursivo. Ademas, por la preferencia de escritores, un hilo
 *          que ya tiene un lock de lector no debe pedir otro: si un escritor
 *          esta esperando, el segundo pedido se bloquearia para siempre.
 */
class WriterPreferringRWLock {
    std::shared_mutex m_rw;
    std::atomic<size_t> m_writersWaiting{0};

public:
    WriterPreferringRWLock() = default;
    WriterPreferringRWLock(const WriterPreferringRWLock&)            = delete;
    WriterPreferringRWLock& operator=(const WriterPreferringRWLock&) = delete;

    /// Lock exclusivo (escritor); los lectores nuevos esperan mientras tanto.
    void lock() {
        m_writersWaiting.fetch_add(1);
        m_rw.lock();
        if (m_writersWaiting.fetch_sub(1) == 1)
            m_writersWaiting.notify_all();
    }

    /// Intenta el lock exclusivo sin esperar.
    bool try_lock() { return m_rw.try_lock(); }

    /// Libera el lock exclusivo.
    void unlock() { m_rw.unlock(); }

    /// Lock compartido (lector); antes cede el paso a un escritor que este esperando.
    void lock_shared() {
        for (size_t waiting; (waiting = m_writersWaiting.load()) > 0; )
            m_writersWaiting.wait(waiting);
        m_rw.lock_shared();
    }

    /// Intenta el lock compartido sin esperar (falla si hay escritores esperando).
    bool try_lock_shared() { return m_writersWaiting.load() == 0 && m_rw.try_lock_shared(); }

    /// Libera el lock compartido.
    void unlock_shared() { m_rw.unlock_shared(); }
};

#endif // __RWLOCK_H__
