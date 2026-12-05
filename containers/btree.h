#ifndef __BTREE_H__
#define __BTREE_H__

/**
 * @file btree.h
 * @brief Arbol B de orden configurable.
 * @ingroup trees
 */

#include "GeneralNode.h"
#include "GeneralIterator.h"
#include "keyedpage.h"
#include "pagedtree.h"

#include <initializer_list>
#include <optional>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief Pagina de un arbol B de orden m: hasta m-1 claves y m hijos.
 * @ingroup trees
 *
 * Toda la logica de la pagina vive en KeyedPage; en un arbol B las claves de
 * las paginas internas son elementos del contenedor (no copias).
 *
 * @tparam T tipo de los valores.
 */
template <typename T>
class BTreePage : public KeyedPage<BTreePage<T>, T> {
public:
    using KeyedPage<BTreePage<T>, T>::KeyedPage;
};

/**
 * @brief Recorrido en orden (o en orden inverso) usando los punteros al padre.
 * @ingroup trees
 * @tparam Page    tipo de pagina (BTreePage).
 * @tparam Reverse true para recorrer de mayor a menor.
 */
template <typename Page, bool Reverse>
class BTreeIterator : public GeneralIterator<BTreeIterator<Page, Reverse>, typename Page::Node> {
public:
    using Node    = typename Page::Node;              ///< Elemento.
    using PagePtr = Page*;                            ///< Puntero a pagina.
    using MySelf  = BTreeIterator<Page, Reverse>;     ///< Este tipo.
    using Parent  = GeneralIterator<MySelf, Node>;    ///< Base CRTP.

private:
    PagePtr m_page = nullptr;
    size_t  m_slot = 0;

    void point(PagePtr page, size_t slot) {
        m_page = page;
        m_slot = slot;
        this->m_ptr = page ? &page->m_keys[slot] : nullptr;
    }

    // Hoja del extremo (izquierdo o derecho segun Reverse)
    static PagePtr edgeLeaf(PagePtr page) {
        while (!page->m_isLeaf)
            page = page->m_pChild[Reverse ? page->m_count : 0];
        return page;
    }

    static size_t edgeSlot(PagePtr leaf) { return Reverse ? leaf->m_count - 1 : 0; }

public:
    /// Iterador en la clave @p slot de @p page (nullptr = fin).
    explicit BTreeIterator(PagePtr page = nullptr, size_t slot = 0) : Parent(page ? &page->m_keys[slot] : nullptr), m_page(page), m_slot(slot) {}

    /// Primer elemento (o el ultimo si Reverse) del arbol con raiz @p root.
    static MySelf make(PagePtr root) {
        if (!root || root->m_count == 0) return MySelf(nullptr);
        PagePtr leaf = edgeLeaf(root);
        return MySelf(leaf, edgeSlot(leaf));
    }

    /// Avanza al siguiente elemento en orden (subiendo por el padre si hace falta).
    MySelf& operator++() {
        if (!m_page) return *this;

        // Pagina interna: el siguiente esta en la hoja extrema del hijo vecino
        if (!m_page->m_isLeaf) {
            PagePtr leaf = edgeLeaf(m_page->m_pChild[Reverse ? m_slot : m_slot + 1]);
            point(leaf, edgeSlot(leaf));
            return *this;
        }

        // Hoja: avanzar dentro de la misma pagina si se puede
        if constexpr (Reverse) {
            if (m_slot > 0) { point(m_page, m_slot - 1); return *this; }
        } else {
            if (m_slot + 1 < m_page->m_count) { point(m_page, m_slot + 1); return *this; }
        }

        // Fin de la hoja: subir hasta encontrar la clave separadora pendiente
        for (PagePtr page = m_page; page->m_parent; page = page->m_parent) {
            PagePtr up = page->m_parent;
            const size_t idx = up->indexOf(page);
            if constexpr (Reverse) {
                if (idx > 0) { point(up, idx - 1); return *this; }
            } else {
                if (idx < up->m_count) { point(up, idx); return *this; }
            }
        }

        point(nullptr, 0);
        return *this;
    }
};

/**
 * @brief Tipos estructurales del arbol B.
 * @ingroup trees
 */
template <typename T>
struct BTreeTraits {
    using Page             = BTreePage<T>;                  ///< Pagina.
    using Node             = typename Page::Node;           ///< Elemento (valor, Ref).
    using ForwardIterator  = BTreeIterator<Page, false>;    ///< Recorrido en orden.
    using BackwardIterator = BTreeIterator<Page, true>;     ///< Recorrido inverso.
};

/// Arbol B ascendente. @ingroup trees
template <typename T>
struct BTreeAscTraits : public AscendingTraits<T>, public BTreeTraits<T> {};

/// Arbol B descendente. @ingroup trees
template <typename T>
struct BTreeDescTraits : public DescendingTraits<T>, public BTreeTraits<T> {};

template <typename Traits, template <typename> typename... Mixins>
class BaseBTree;

/// Arbol B con los mixins habituales del repositorio. @ingroup trees
template <typename Traits>
using BTree = BaseBTree<Traits, Callable, Applicable, Searchable, ReverseCallable, Printable, Readable>;

/**
 * @brief Arbol B clasico (Bayer y McCreight): las claves viven en todas las paginas.
 * @ingroup trees
 *
 * Una pagina de orden @c m guarda entre ceil(m/2)-1 y m-1 claves (la raiz puede
 * tener menos) y todas las hojas estan a la misma profundidad. Admite valores
 * duplicados: los iguales se recorren en orden de llegada.
 *
 * @tparam Traits BTreeAscTraits o BTreeDescTraits (o equivalentes).
 * @tparam Mixins mixins de GeneralContainer.
 *
 * @invariant isValid(): claves ordenadas, ocupacion de cada pagina, hojas al
 *            mismo nivel y punteros al padre consistentes.
 */
template <typename Traits, template <typename> typename... Mixins>
class BaseBTree : public BasePagedTree<Traits, Mixins...> {
public:
    using MySelf           = BaseBTree;                         ///< Este tipo.
    using Base             = BasePagedTree<Traits, Mixins...>;  ///< Base paginada.
    using typename Base::value_type;
    using typename Base::Node;
    using typename Base::ForwardIterator;
    using typename Base::Page;
    using typename Base::PagePtr;
    using BackwardIterator = typename Traits::BackwardIterator; ///< Recorrido inverso.
    using Compare          = typename Traits::Compare;          ///< Comparador de valores.
    /// Clave que sube al padre junto con la nueva pagina derecha tras un split.
    using Promotion        = std::optional<std::pair<Node, PagePtr>>;

    /// Orden minimo admitido; un orden menor se ajusta a este.
    static constexpr size_t kMinOrder = 3;

protected:
    using Base::m_root;
    using Base::m_size;
    using Base::m_order;

    /// Ajusta un orden menor que kMinOrder al minimo.
    static size_t fixOrder(size_t order) { return order < kMinOrder ? kMinOrder : order; }

    /// Inserta en el subarbol de @p page; devuelve la promocion si la pagina se partio.
    Promotion insertRec(PagePtr page, const value_type& value, Ref ref);
    /// Elimina la primera ocurrencia (o el par exacto si hay @p ref) del subarbol.
    bool eraseRec(PagePtr page, const value_type& value, std::optional<Ref> ref);
    /// Quita y devuelve el minimo del subarbol, reparando en el camino.
    Node popMin(PagePtr page);
    /// Repara el hijo @p slot si quedo deficiente (prestamo o fusion).
    void repairChild(PagePtr parent, size_t slot);
    /// Si la raiz quedo vacia, su unico hijo pasa a ser la raiz.
    void shrinkRoot();
    /// Elimina @p value (o el par exacto con @p ref); lanza std::out_of_range si no existe.
    void removeImpl(const value_type& value, std::optional<Ref> ref);
    /// Verifica recursivamente las invariantes del subarbol de @p page dentro de [low, high].
    bool checkPage(PagePtr page, PagePtr parent, size_t depth, const Node* low, const Node* high,
                   std::optional<size_t>& leafDepth, size_t& total) const;

    bool checkInvariants() const override {
        if (!m_root) return m_size == 0;
        std::optional<size_t> leafDepth;
        size_t total = 0;
        return checkPage(m_root, nullptr, 0, nullptr, nullptr, leafDepth, total) && total == m_size;
    }

    const char* binaryTag() const override { return "BTR1"; }

public:
    /// Crea un arbol vacio de orden @p order (minimo kMinOrder).
    explicit BaseBTree(size_t order = kMinOrder) : ContainerCore<Traits>(), Base(fixOrder(order)) {}
    /// Copia profunda: conserva la forma de @p another.
    BaseBTree(const BaseBTree& another) : ContainerCore<Traits>(), Base(another) { this->copyFrom(another); }
    /// Toma las paginas de @p another, que queda vacio.
    BaseBTree(BaseBTree&& another) noexcept : ContainerCore<Traits>(), Base(another) { this->moveFrom(another); }
    /// Inserta cada par (valor, Ref) en un arbol de orden @p order.
    BaseBTree(std::initializer_list<std::pair<value_type, Ref>> values, size_t order = kMinOrder);

    /// Copia profunda.
    BaseBTree& operator=(const BaseBTree& another) { this->copyFrom(another); return *this; }
    /// Movimiento.
    BaseBTree& operator=(BaseBTree&& another) noexcept { this->moveFrom(another); return *this; }

    ~BaseBTree() override = default;

    /**
     * @brief Inserta el par (value, ref); los duplicados van despues de los iguales.
     * @complexity O(m log_m n)
     */
    void insert(const value_type& value, Ref ref);

    /// Igual que insert(); requerido por ContainerCore.
    void push_back(const value_type& value, Ref ref) override {
        insert(value, ref);
    }

    /**
     * @brief Elimina la primera ocurrencia (en orden) de @p value.
     * @throws std::out_of_range si no existe.
     */
    void remove(const value_type& value) { removeImpl(value, std::nullopt); }
    /**
     * @brief Elimina exactamente el par (value, ref): util con valores duplicados.
     * @throws std::out_of_range si no existe.
     */
    void remove(const value_type& value, Ref ref) { removeImpl(value, ref); }

    /**
     * @brief Busca la primera ocurrencia de @p value.
     * @return el elemento, o std::nullopt si no existe.
     * @complexity O(log n)
     */
    std::optional<Node> find(const value_type& value) const;

    /// Iterador inverso al ultimo elemento.
    BackwardIterator rbegin() const {
        auto lock = this->readLock();
        return BackwardIterator::make(m_root);
    }
    /// Fin del recorrido inverso.
    BackwardIterator rend() const { return BackwardIterator(nullptr); }

    /// Por niveles: al releer el archivo los primeros insertados quedan arriba.
    void save(std::ostream& os) const {
        auto lock = this->readLock();
        std::string sep;
        os << "[";

        std::queue<PagePtr> pending;
        if (m_root) pending.push(m_root);

        while (!pending.empty()) {
            PagePtr page = pending.front();
            pending.pop();

            for (size_t i = 0; i < page->m_count; ++i) {
                os << sep << page->m_keys[i];
                sep = ",";
            }
            for (size_t i = 0; !page->m_isLeaf && i <= page->m_count; ++i)
                pending.push(page->m_pChild[i]);
        }

        os << "]";
    }

    /// Escribe el arbol con save().
    friend std::ostream& operator<<(std::ostream& os, const BaseBTree& tree) {
        tree.save(os);
        return os;
    }
};

template <typename Traits, template <typename> typename... Mixins>
BaseBTree<Traits, Mixins...>::BaseBTree(std::initializer_list<std::pair<value_type, Ref>> values, size_t order)
    : ContainerCore<Traits>(), Base(fixOrder(order)) {
    for (const auto& value : values)
        push_back(value.first, value.second);
}

template <typename Traits, template <typename> typename... Mixins>
auto BaseBTree<Traits, Mixins...>::insertRec(PagePtr page, const value_type& value, Ref ref) -> Promotion {
    const size_t slot = page->template upperSlot<Compare>(value);

    if (page->m_isLeaf) {
        page->insertAt(slot, Node(value, ref));
    } else if (auto promoted = insertRec(page->m_pChild[slot], value, ref)) {
        page->insertAt(slot, promoted->first, promoted->second);
    }

    if (!page->overflowed()) return std::nullopt;
    return page->splitHalf();
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBTree<Traits, Mixins...>::insert(const value_type& value, Ref ref) {
    auto lock = this->writeLock();
    if (!m_root) m_root = new Page(m_order);

    // Si la raiz se parte, el arbol crece un nivel hacia arriba
    if (auto promoted = insertRec(m_root, value, ref)) {
        PagePtr top = new Page(m_order, false);
        top->m_pChild[0]  = m_root;
        m_root->m_parent  = top;
        top->insertAt(0, promoted->first, promoted->second);
        m_root = top;
    }
    ++m_size;
}

template <typename Traits, template <typename> typename... Mixins>
auto BaseBTree<Traits, Mixins...>::find(const value_type& value) const -> std::optional<Node> {
    auto lock = this->readLock();
    // Con duplicados la primera ocurrencia puede estar en el hijo izquierdo
    // de una clave igual: se baja siempre por el primer slot >= value
    std::optional<Node> found;
    for (PagePtr page = m_root; page; ) {
        const size_t slot = page->template lowerSlot<Compare>(value);
        if (slot < page->m_count && !Compare()(value, page->m_keys[slot].getValue()))
            found = page->m_keys[slot];
        page = page->m_isLeaf ? nullptr : page->m_pChild[slot];
    }
    return found;
}

template <typename Traits, template <typename> typename... Mixins>
bool BaseBTree<Traits, Mixins...>::eraseRec(PagePtr page, const value_type& value, std::optional<Ref> ref) {
    // Con duplicados los iguales pueden repartirse entre varias claves y sus
    // subarboles: se revisa todo el rango [lo, hi] en orden
    const size_t lo = page->template lowerSlot<Compare>(value);
    const size_t hi = page->template upperSlot<Compare>(value);

    for (size_t slot = lo; slot <= hi; ++slot) {
        if (!page->m_isLeaf && eraseRec(page->m_pChild[slot], value, ref)) {
            repairChild(page, slot);
            return true;
        }

        if (slot == hi) break;
        if (ref && page->m_keys[slot].getRef() != *ref) continue;

        if (page->m_isLeaf) {
            page->eraseAt(slot);
        } else {
            // Clave interna: se reemplaza por su sucesor
            page->m_keys[slot] = popMin(page->m_pChild[slot + 1]);
            repairChild(page, slot + 1);
        }
        return true;
    }
    return false;
}

template <typename Traits, template <typename> typename... Mixins>
auto BaseBTree<Traits, Mixins...>::popMin(PagePtr page) -> Node {
    if (page->m_isLeaf) {
        Node smallest = page->m_keys[0];
        for (size_t j = 0; j + 1 < page->m_count; ++j)
            page->m_keys[j] = page->m_keys[j + 1];
        --page->m_count;
        return smallest;
    }

    Node smallest = popMin(page->m_pChild[0]);
    repairChild(page, 0);
    return smallest;
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBTree<Traits, Mixins...>::repairChild(PagePtr parent, size_t slot) {
    if (!parent->m_pChild[slot]->deficient()) return;

    if (slot > 0 && parent->m_pChild[slot - 1]->hasSpare())
        parent->rotateFromLeft(slot);
    else if (slot < parent->m_count && parent->m_pChild[slot + 1]->hasSpare())
        parent->rotateFromRight(slot);
    else
        parent->fuseWithNext(slot > 0 ? slot - 1 : slot);
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBTree<Traits, Mixins...>::shrinkRoot() {
    if (!m_root || m_root->m_count > 0) return;

    PagePtr old = m_root;
    m_root = old->m_isLeaf ? nullptr : std::exchange(old->m_pChild[0], nullptr);
    if (m_root) m_root->m_parent = nullptr;
    delete old;
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBTree<Traits, Mixins...>::removeImpl(const value_type& value, std::optional<Ref> ref) {
    auto lock = this->writeLock();
    if (!m_root || !eraseRec(m_root, value, ref))
        throw std::out_of_range("BTree::remove: valor no encontrado");
    shrinkRoot();
    --m_size;
}

template <typename Traits, template <typename> typename... Mixins>
bool BaseBTree<Traits, Mixins...>::checkPage(PagePtr page, PagePtr parent, size_t depth,
                                             const Node* low, const Node* high,
                                             std::optional<size_t>& leafDepth, size_t& total) const {
    if (!page || page->m_parent != parent || page->overflowed()) return false;
    if (parent ? page->deficient() : page->m_count == 0) return false;

    for (size_t i = 0; i < page->m_count; ++i) {
        const auto& key = page->m_keys[i].getValue();
        if (i > 0 && Compare()(key, page->m_keys[i - 1].getValue())) return false;
        if (low  && Compare()(key, low->getValue()))  return false;
        if (high && Compare()(high->getValue(), key)) return false;
    }
    total += page->m_count;

    if (page->m_isLeaf) {
        if (!leafDepth) leafDepth = depth;
        return *leafDepth == depth;
    }

    for (size_t i = 0; i <= page->m_count; ++i) {
        const Node* from = i > 0 ? &page->m_keys[i - 1] : low;
        const Node* to   = i < page->m_count ? &page->m_keys[i] : high;
        if (!checkPage(page->m_pChild[i], page, depth + 1, from, to, leafDepth, total))
            return false;
    }
    return true;
}

template <typename T> using AscendingBTree  = BTree<BTreeAscTraits<T>>;   ///< Arbol B ascendente.
template <typename T> using DescendingBTree = BTree<BTreeDescTraits<T>>;  ///< Arbol B descendente.

#endif // __BTREE_H__
