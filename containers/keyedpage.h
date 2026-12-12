#ifndef __KEYEDPAGE_H__
#define __KEYEDPAGE_H__

/**
 * @file keyedpage.h
 * @brief Pagina ordenada por claves, comun al arbol B y al arbol B+.
 * @ingroup trees
 */

#include <cstdint>
#include <stdexcept>
#include <utility>

#include "GeneralNode.h"
#include "../utilities/binaryio.h"

/**
 * @brief Pagina de orden @c m con claves ordenadas e hijos, reutilizable por CRTP.
 * @ingroup trees
 *
 * Una pagina de orden @c m guarda hasta @c m-1 claves y @c m hijos. Los arreglos
 * reservan una clave y un hijo extra para que la pagina pueda desbordarse un
 * momento antes de partirse.
 *
 * Las operaciones de rotacion y fusion (@ref rotateFromLeft, @ref rotateFromRight,
 * @ref fuseWithNext) pasan la clave separadora a traves del padre, como en un
 * arbol B clasico. El arbol B+ las usa solo para paginas internas; sus hojas
 * tienen operaciones propias (ver BPlusPage).
 *
 * @tparam Derived tipo concreto de la pagina (CRTP), p. ej. BTreePage<T>.
 * @tparam T       tipo de los valores guardados.
 *
 * @invariant @c m_count <= @c m_order - 1 fuera de una insercion en curso.
 * @invariant Si la pagina es interna, tiene @c m_count + 1 hijos no nulos.
 */
template <typename Derived, typename T>
class KeyedPage {
public:
    using value_type = T;                ///< Tipo de los valores.
    using Node       = GeneralNode<T>;   ///< Par (valor, Ref) guardado en cada slot.
    using PagePtr    = Derived*;         ///< Puntero a la pagina concreta.

    size_t   m_order  = 3;        ///< Orden: numero maximo de hijos.
    size_t   m_count  = 0;        ///< Claves usadas.
    bool     m_isLeaf = true;     ///< true si la pagina no tiene hijos.
    Node*    m_keys   = nullptr;  ///< Claves (m_order slots, uno de desborde).
    PagePtr* m_pChild = nullptr;  ///< Hijos (m_order + 1 slots, uno de desborde).
    PagePtr  m_parent = nullptr;  ///< Pagina padre (nullptr en la raiz).

    /**
     * @brief Crea una pagina vacia.
     * @param order orden del arbol.
     * @param leaf  true si la pagina es hoja.
     */
    KeyedPage(size_t order, bool leaf = true)
        : m_order(order), m_isLeaf(leaf), m_keys(new Node[order]), m_pChild(new PagePtr[order + 1]()) {}

    KeyedPage(const KeyedPage&)            = delete;
    KeyedPage& operator=(const KeyedPage&) = delete;

    /// Libera recursivamente los hijos.
    ~KeyedPage() {
        for (size_t i = 0; !m_isLeaf && i <= m_count; ++i)
            delete m_pChild[i];
        delete[] m_pChild;
        delete[] m_keys;
    }

    /// Minimo de claves en una pagina que no es raiz: ceil(m/2) - 1.
    size_t minKeys()    const { return (m_order + 1) / 2 - 1; }
    /// true si la pagina tiene m claves y debe partirse.
    bool   overflowed() const { return m_count >= m_order; }
    /// true si la pagina quedo por debajo del minimo.
    bool   deficient()  const { return m_count < minKeys(); }
    /// true si puede prestar una clave sin quedar deficiente.
    bool   hasSpare()   const { return m_count > minKeys(); }

    /// true si la pagina es hoja.
    bool    isLeaf()          const { return m_isLeaf; }
    /// Numero de hijos: 0 en hojas, m_count + 1 en paginas internas.
    size_t  childCount()      const { return m_isLeaf ? 0 : m_count + 1; }
    /// Hijo @p i.
    PagePtr child(size_t i)   const { return m_pChild[i]; }

    /**
     * @brief Primer slot cuya clave no es menor que @p value.
     * @complexity O(log m)
     */
    template <typename Compare>
    size_t lowerSlot(const value_type& value) const {
        size_t lo = 0, hi = m_count;
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            if (Compare()(m_keys[mid].getValue(), value)) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    /**
     * @brief Primer slot cuya clave va despues de @p value.
     *
     * Los iguales quedan antes, asi los duplicados conservan su orden de llegada.
     * @complexity O(log m)
     */
    template <typename Compare>
    size_t upperSlot(const value_type& value) const {
        size_t lo = 0, hi = m_count;
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            if (Compare()(value, m_keys[mid].getValue())) hi = mid;
            else lo = mid + 1;
        }
        return lo;
    }

    /// Posicion de @p child entre los hijos (m_count + 1 si no esta).
    size_t indexOf(const Derived* child) const {
        size_t i = 0;
        while (i <= m_count && m_pChild[i] != child) ++i;
        return i;
    }

    /**
     * @brief Inserta la clave en @p slot y @p right como su hijo derecho.
     * @complexity O(m)
     */
    void insertAt(size_t slot, const Node& node, PagePtr right = nullptr) {
        for (size_t j = m_count; j > slot; --j)
            m_keys[j] = m_keys[j - 1];
        for (size_t j = m_count + 1; j > slot + 1; --j)
            m_pChild[j] = m_pChild[j - 1];

        m_keys[slot]       = node;
        m_pChild[slot + 1] = right;
        if (right) right->m_parent = self();
        ++m_count;
    }

    /**
     * @brief Quita la clave de @p slot junto con su hijo derecho.
     * @return la clave quitada.
     * @complexity O(m)
     */
    Node eraseAt(size_t slot) {
        Node removed = m_keys[slot];
        for (size_t j = slot; j + 1 < m_count; ++j)
            m_keys[j] = m_keys[j + 1];
        for (size_t j = slot + 1; j < m_count; ++j)
            m_pChild[j] = m_pChild[j + 1];

        m_pChild[m_count] = nullptr;
        --m_count;
        return removed;
    }

    /**
     * @brief La pagina se parte a si misma empujando la mediana hacia arriba.
     *
     * Se queda con la mitad izquierda y devuelve la mediana, que sube al padre
     * y desaparece de este nivel, junto con la nueva pagina derecha.
     * @complexity O(m)
     */
    std::pair<Node, PagePtr> splitHalf() {
        const size_t mid = m_count / 2;
        PagePtr sibling  = new Derived(m_order, m_isLeaf);
        sibling->m_parent = m_parent;

        for (size_t j = mid + 1; j < m_count; ++j)
            sibling->m_keys[sibling->m_count++] = m_keys[j];

        if (!m_isLeaf) {
            for (size_t j = mid + 1; j <= m_count; ++j) {
                PagePtr moved = std::exchange(m_pChild[j], nullptr);
                sibling->m_pChild[j - mid - 1] = moved;
                moved->m_parent = sibling;
            }
        }

        Node median = m_keys[mid];
        m_count = mid;
        return {median, sibling};
    }

    /// El hijo @p slot toma una clave de su hermano izquierdo (rotacion a la derecha).
    void rotateFromLeft(size_t slot) {
        PagePtr target = m_pChild[slot];
        PagePtr donor  = m_pChild[slot - 1];

        for (size_t j = target->m_count; j > 0; --j)
            target->m_keys[j] = target->m_keys[j - 1];
        if (!target->m_isLeaf) {
            for (size_t j = target->m_count + 1; j > 0; --j)
                target->m_pChild[j] = target->m_pChild[j - 1];
            target->m_pChild[0] = std::exchange(donor->m_pChild[donor->m_count], nullptr);
            target->m_pChild[0]->m_parent = target;
        }

        target->m_keys[0] = m_keys[slot - 1];
        ++target->m_count;
        m_keys[slot - 1] = donor->m_keys[--donor->m_count];
    }

    /// El hijo @p slot toma una clave de su hermano derecho (rotacion a la izquierda).
    void rotateFromRight(size_t slot) {
        PagePtr target = m_pChild[slot];
        PagePtr donor  = m_pChild[slot + 1];

        target->m_keys[target->m_count] = m_keys[slot];
        if (!target->m_isLeaf) {
            target->m_pChild[target->m_count + 1] = donor->m_pChild[0];
            donor->m_pChild[0]->m_parent = target;
        }
        ++target->m_count;
        m_keys[slot] = donor->m_keys[0];

        for (size_t j = 0; j + 1 < donor->m_count; ++j)
            donor->m_keys[j] = donor->m_keys[j + 1];
        if (!donor->m_isLeaf) {
            for (size_t j = 0; j < donor->m_count; ++j)
                donor->m_pChild[j] = donor->m_pChild[j + 1];
            donor->m_pChild[donor->m_count] = nullptr;
        }
        --donor->m_count;
    }

    /// Une el hijo @p slot, la clave separadora y el hijo @p slot + 1.
    void fuseWithNext(size_t slot) {
        PagePtr left  = m_pChild[slot];
        PagePtr right = m_pChild[slot + 1];

        left->m_keys[left->m_count] = m_keys[slot];
        for (size_t j = 0; j < right->m_count; ++j)
            left->m_keys[left->m_count + 1 + j] = right->m_keys[j];

        if (!left->m_isLeaf) {
            for (size_t j = 0; j <= right->m_count; ++j) {
                PagePtr moved = std::exchange(right->m_pChild[j], nullptr);
                left->m_pChild[left->m_count + 1 + j] = moved;
                moved->m_parent = left;
            }
        }

        left->m_count += 1 + right->m_count;
        right->m_count = 0;
        eraseAt(slot);
        delete right;
    }

    /**
     * @brief Copia profunda del subarbol.
     * @param source subarbol a copiar (puede ser nullptr).
     * @param parent padre que tendra la copia.
     */
    static PagePtr clone(const Derived* source, PagePtr parent) {
        if (!source) return nullptr;
        PagePtr copy  = new Derived(source->m_order, source->m_isLeaf);
        copy->m_parent = parent;
        copy->m_count  = source->m_count;

        for (size_t j = 0; j < source->m_count; ++j)
            copy->m_keys[j] = source->m_keys[j];
        for (size_t j = 0; !source->m_isLeaf && j <= source->m_count; ++j)
            copy->m_pChild[j] = clone(source->m_pChild[j], copy);
        return copy;
    }

    /**
     * @brief Escribe el subarbol en preorden: hoja, cantidad, claves y luego los hijos.
     * @ingroup persistence
     */
    void writeBinary(std::ostream& os) const {
        WriteBinary(os, static_cast<std::uint8_t>(m_isLeaf));
        WriteBinary(os, static_cast<std::uint64_t>(m_count));
        for (size_t j = 0; j < m_count; ++j)
            WriteBinary(os, m_keys[j]);
        for (size_t j = 0; !m_isLeaf && j <= m_count; ++j)
            m_pChild[j]->writeBinary(os);
    }

    /**
     * @brief Reconstruye un subarbol escrito con writeBinary().
     * @throws std::runtime_error si el archivo esta truncado o una pagina excede el orden.
     * @ingroup persistence
     */
    static PagePtr readBinary(std::istream& is, size_t order, PagePtr parent) {
        std::uint8_t  leaf  = 0;
        std::uint64_t count = 0;
        ReadBinary(is, leaf);
        ReadBinary(is, count);
        if (count >= order)
            throw std::runtime_error("readBinary: pagina con mas claves que el orden");

        PagePtr page  = new Derived(order, leaf != 0);
        page->m_parent = parent;
        try {
            for (; page->m_count < count; ++page->m_count)
                ReadBinary(is, page->m_keys[page->m_count]);
            for (size_t j = 0; !page->m_isLeaf && j <= page->m_count; ++j)
                page->m_pChild[j] = readBinary(is, order, page);
        } catch (...) {
            delete page;
            throw;
        }
        return page;
    }

private:
    PagePtr self() { return static_cast<PagePtr>(this); }
};

#endif // __KEYEDPAGE_H__
