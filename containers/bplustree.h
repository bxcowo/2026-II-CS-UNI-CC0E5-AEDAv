#ifndef __BPLUSTREE_H__
#define __BPLUSTREE_H__

/**
 * @file bplustree.h
 * @brief Arbol B+ con hojas enlazadas y orden configurable.
 * @ingroup trees
 */

#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "GeneralNode.h"
#include "GeneralIterator.h"
#include "keyedpage.h"
#include "pagedtree.h"

/**
 * @brief Pagina de un arbol B+.
 * @ingroup trees
 *
 * - En las **hojas**, las claves son los elementos (valor, Ref) del contenedor
 *   y las hojas forman una lista doblemente enlazada (@c m_prev / @c m_next).
 * - En las **paginas internas**, las claves son *separadores*: copias de claves
 *   de las hojas que solo sirven para guiar la busqueda.
 *
 * @tparam T tipo de los valores.
 */
template <typename T>
class BPlusPage : public KeyedPage<BPlusPage<T>, T> {
public:
    using Base    = KeyedPage<BPlusPage<T>, T>;   ///< Pagina con claves.
    using typename Base::Node;
    using typename Base::PagePtr;
    using Base::KeyedPage;

    PagePtr m_prev = nullptr;   ///< Hoja anterior (solo en hojas).
    PagePtr m_next = nullptr;   ///< Hoja siguiente (solo en hojas).

    /**
     * @brief Parte una hoja desbordada copiando el separador hacia arriba (copy-up).
     *
     * La hoja se queda con la mitad izquierda; la nueva hoja derecha se enlaza
     * en la lista de hojas. El separador devuelto es una copia de la primera
     * clave de la hoja derecha, que **sigue estando** en la hoja.
     *
     * @return el separador y la nueva hoja derecha.
     * @complexity O(m)
     */
    std::pair<Node, PagePtr> splitLeaf() {
        const size_t mid = this->m_count / 2;
        PagePtr sibling  = new BPlusPage(this->m_order, true);
        sibling->m_parent = this->m_parent;

        for (size_t j = mid; j < this->m_count; ++j)
            sibling->m_keys[sibling->m_count++] = this->m_keys[j];
        this->m_count = mid;

        sibling->m_next = m_next;
        sibling->m_prev = this;
        if (m_next) m_next->m_prev = sibling;
        m_next = sibling;

        return {sibling->m_keys[0], sibling};
    }
};

/**
 * @brief Recorrido de un arbol B+ siguiendo la lista de hojas.
 * @ingroup trees
 *
 * Cada paso cuesta O(1): no hace falta subir por el arbol.
 *
 * @tparam Page    BPlusPage.
 * @tparam Reverse true para recorrer de la ultima hoja a la primera.
 */
template <typename Page, bool Reverse>
class BPlusIterator : public GeneralIterator<BPlusIterator<Page, Reverse>, typename Page::Node> {
public:
    using Node    = typename Page::Node;                    ///< Elemento.
    using PagePtr = Page*;                                  ///< Puntero a pagina.
    using MySelf  = BPlusIterator<Page, Reverse>;           ///< Este tipo.
    using Parent  = GeneralIterator<MySelf, Node>;          ///< Base CRTP.

private:
    PagePtr m_page = nullptr;
    size_t  m_slot = 0;

    void point(PagePtr page, size_t slot) {
        m_page = page;
        m_slot = slot;
        this->m_ptr = page ? &page->m_keys[slot] : nullptr;
    }

public:
    /// Iterador en la hoja @p page, posicion @p slot (nullptr = fin).
    explicit BPlusIterator(PagePtr page = nullptr, size_t slot = 0)
        : Parent(page ? &page->m_keys[slot] : nullptr), m_page(page), m_slot(slot) {}

    /// Primer elemento (o el ultimo si Reverse) del arbol con raiz @p root.
    static MySelf make(PagePtr root) {
        if (!root || root->m_count == 0) return MySelf(nullptr);
        PagePtr page = root;
        while (!page->m_isLeaf)
            page = page->m_pChild[Reverse ? page->m_count : 0];
        return MySelf(page, Reverse ? page->m_count - 1 : 0);
    }

    /// Avanza al siguiente elemento de la lista de hojas.
    MySelf& operator++() {
        if (!m_page) return *this;
        if constexpr (Reverse) {
            if (m_slot > 0) point(m_page, m_slot - 1);
            else if (PagePtr prev = m_page->m_prev) point(prev, prev->m_count - 1);
            else point(nullptr, 0);
        } else {
            if (m_slot + 1 < m_page->m_count) point(m_page, m_slot + 1);
            else if (PagePtr next = m_page->m_next) point(next, 0);
            else point(nullptr, 0);
        }
        return *this;
    }
};

/**
 * @brief Tipos estructurales del arbol B+.
 * @ingroup trees
 */
template <typename T>
struct BPlusTreeTraits {
    using Page             = BPlusPage<T>;                  ///< Pagina.
    using Node             = typename Page::Node;           ///< Elemento (valor, Ref).
    using ForwardIterator  = BPlusIterator<Page, false>;    ///< Recorrido por hojas.
    using BackwardIterator = BPlusIterator<Page, true>;     ///< Recorrido inverso por hojas.
};

/// Arbol B+ ascendente. @ingroup trees
template <typename T>
struct BPlusTreeAscTraits : public AscendingTraits<T>, public BPlusTreeTraits<T> {};

/// Arbol B+ descendente. @ingroup trees
template <typename T>
struct BPlusTreeDescTraits : public DescendingTraits<T>, public BPlusTreeTraits<T> {};

template <typename Traits, template <typename> typename... Mixins>
class BaseBPlusTree;

/// Arbol B+ con los mixins habituales del repositorio. @ingroup trees
template <typename Traits>
using BPlusTree = BaseBPlusTree<Traits, Callable, Applicable, Searchable, ReverseCallable, Printable, Readable>;

/**
 * @brief Arbol B+ (Comer, 1979): los elementos viven solo en las hojas enlazadas.
 * @ingroup trees
 *
 * Diferencias con BaseBTree:
 * - las paginas internas guardan separadores (copias) y no elementos;
 * - al partir una hoja el separador se **copia** hacia arriba (copy-up); al
 *   partir una pagina interna la mediana **sube** y deja ese nivel (push-up);
 * - las hojas forman una lista doblemente enlazada, asi que los recorridos y
 *   las consultas por rango no necesitan subir por el arbol.
 *
 * Convencion de separadores: el hijo @c i contiene claves @c k con
 * `sep[i-1] <= k <= sep[i]`. Con esa convencion se admiten duplicados: la
 * insercion baja por el primer separador mayor que el valor (los iguales se
 * recorren en orden de llegada) y la busqueda baja por el primero mayor o
 * igual, que lleva a la primera ocurrencia.
 *
 * El borrado no actualiza los separadores: uno viejo sigue guiando bien la
 * busqueda. Cuando una pagina queda deficiente se presta un elemento de un
 * hermano (actualizando el separador en el padre) o se fusiona con el.
 *
 * @tparam Traits BPlusTreeAscTraits o BPlusTreeDescTraits (o equivalentes).
 * @tparam Mixins mixins de GeneralContainer.
 *
 * @invariant isValid(): ocupacion, orden de las claves, separadores que
 *            acotan sus subarboles, hojas al mismo nivel y lista de hojas
 *            completa, ordenada y con @c m_prev consistente.
 */
template <typename Traits, template <typename> typename... Mixins>
class BaseBPlusTree : public BasePagedTree<Traits, Mixins...> {
public:
    using MySelf           = BaseBPlusTree;                     ///< Este tipo.
    using Base             = BasePagedTree<Traits, Mixins...>;  ///< Base paginada.
    using typename Base::value_type;
    using typename Base::Node;
    using typename Base::ForwardIterator;
    using typename Base::Page;
    using typename Base::PagePtr;
    using BackwardIterator = typename Traits::BackwardIterator; ///< Recorrido inverso.
    using Compare          = typename Traits::Compare;          ///< Comparador.
    /// Separador que sube al padre junto con la nueva pagina derecha.
    using Promotion        = std::optional<std::pair<Node, PagePtr>>;

    /// Orden minimo admitido.
    static constexpr size_t kMinOrder = 3;

protected:
    using Base::m_root;
    using Base::m_size;
    using Base::m_order;

    /// Ajusta un orden menor que kMinOrder al minimo.
    static size_t fixOrder(size_t order) { return order < kMinOrder ? kMinOrder : order; }

    /// Inserta en el subarbol de @p page; devuelve la promocion si la pagina se partio.
    Promotion insertRec(PagePtr page, const value_type& value, Ref ref);

    /// Hoja donde estaria la primera ocurrencia de @p value.
    PagePtr lowerLeaf(const value_type& value) const {
        PagePtr page = m_root;
        while (page && !page->m_isLeaf)
            page = page->m_pChild[page->template lowerSlot<Compare>(value)];
        return page;
    }

    /// Primera posicion (hoja, slot) cuya clave no es menor que @p value.
    std::pair<PagePtr, size_t> lowerPosition(const value_type& value) const {
        PagePtr leaf = lowerLeaf(value);
        if (!leaf) return {nullptr, 0};
        size_t slot = leaf->template lowerSlot<Compare>(value);
        // La posicion puede estar al inicio de la hoja siguiente
        if (slot == leaf->m_count) {
            leaf = leaf->m_next;
            slot = 0;
        }
        return {leaf, slot};
    }

    /// Repara las paginas deficientes desde @p page hacia la raiz.
    void rebalance(PagePtr page);
    /// Une la hoja @p slot con la hoja @p slot + 1 del mismo padre.
    void mergeLeaves(PagePtr parent, size_t slot);
    /// Si la raiz quedo sin claves, baja un nivel (o se vacia).
    void shrinkRoot();
    /// Elimina @p value (o el par exacto con @p ref); lanza std::out_of_range si no existe.
    void removeImpl(const value_type& value, std::optional<Ref> ref);

    /// Verifica el subarbol de @p page y acumula sus hojas en orden en @p leaves.
    bool checkPage(PagePtr page, PagePtr parent, size_t depth, const Node* low, const Node* high,
                   std::optional<size_t>& leafDepth, std::vector<PagePtr>& leaves) const;

    bool checkInvariants() const override;

    /// Reconstruye la lista de hojas despues de clonar o cargar.
    void afterRebuild() override {
        PagePtr previous = nullptr;
        linkLeaves(m_root, previous);
        if (previous) previous->m_next = nullptr;
    }

    std::string_view binaryTag() const override { return "BPT1"; }

private:
    static void linkLeaves(PagePtr page, PagePtr& previous) {
        if (!page) return;
        if (!page->m_isLeaf) {
            for (size_t i = 0; i <= page->m_count; ++i)
                linkLeaves(page->m_pChild[i], previous);
            return;
        }
        page->m_prev = previous;
        if (previous) previous->m_next = page;
        previous = page;
    }

public:
    /// Crea un arbol vacio de orden @p order (minimo kMinOrder).
    explicit BaseBPlusTree(size_t order = kMinOrder) : ContainerCore<Traits>(), Base(fixOrder(order)) {}
    /// Copia profunda: conserva la forma de @p another.
    BaseBPlusTree(const BaseBPlusTree& another) : ContainerCore<Traits>(), Base(another) { this->copyFrom(another); }
    /// Toma las paginas de @p another, que queda vacio.
    BaseBPlusTree(BaseBPlusTree&& another) noexcept : ContainerCore<Traits>(), Base(another) { this->moveFrom(another); }
    /// Inserta cada par (valor, Ref) en un arbol de orden @p order.
    BaseBPlusTree(std::initializer_list<std::pair<value_type, Ref>> values, size_t order = kMinOrder)
        : ContainerCore<Traits>(), Base(fixOrder(order)) {
        for (const auto& value : values)
            insert(value.first, value.second);
    }

    /// Copia profunda.
    BaseBPlusTree& operator=(const BaseBPlusTree& another) { this->copyFrom(another); return *this; }
    /// Movimiento.
    BaseBPlusTree& operator=(BaseBPlusTree&& another) noexcept { this->moveFrom(another); return *this; }

    ~BaseBPlusTree() override = default;

    /**
     * @brief Inserta el par (value, ref) en su hoja; los duplicados van despues de los iguales.
     * @complexity O(m log_m n)
     */
    void insert(const value_type& value, Ref ref);

    /// Igual que insert(); requerido por ContainerCore.
    void push_back(const value_type& value, Ref ref) override { insert(value, ref); }

    /**
     * @brief Elimina la primera ocurrencia (en orden) de @p value.
     * @throws std::out_of_range si no existe.
     * @complexity O(m log_m n) mas los duplicados recorridos.
     */
    void remove(const value_type& value) { removeImpl(value, std::nullopt); }

    /**
     * @brief Elimina exactamente el par (value, ref).
     * @throws std::out_of_range si no existe.
     */
    void remove(const value_type& value, Ref ref) { removeImpl(value, ref); }

    /**
     * @brief Busca la primera ocurrencia de @p value.
     * @return el elemento, o std::nullopt si no existe.
     * @complexity O(log n)
     */
    std::optional<Node> find(const value_type& value) const {
        auto lock = this->readLock();
        auto [leaf, slot] = lowerPosition(value);
        if (!leaf || Compare()(value, leaf->m_keys[slot].getValue())) return std::nullopt;
        return leaf->m_keys[slot];
    }

    /// true si existe algun elemento igual a @p value.
    bool contains(const value_type& value) const { return find(value).has_value(); }

    /**
     * @brief Iterador al primer elemento que no va antes de @p value.
     *
     * El iterador recorre la lista de hojas; no mantiene el lock, asi que no
     * debe usarse mientras otro hilo modifica el arbol (ver range()).
     */
    ForwardIterator lower_bound(const value_type& value) const {
        auto lock = this->readLock();
        auto [leaf, slot] = lowerPosition(value);
        return ForwardIterator(leaf, slot);
    }

    /**
     * @brief Visita en orden los elementos @c k con `lo <= k <= hi`.
     *
     * Mantiene el lock de lector durante todo el recorrido, asi que es seguro
     * con escritores concurrentes. @p visit no debe modificar el arbol.
     *
     * @param lo    limite inferior (segun Compare).
     * @param hi    limite superior (segun Compare).
     * @param visit funcion `visit(const Node&)`.
     * @return el numero de elementos visitados.
     * @complexity O(log n + k)
     */
    template <typename Visit>
    size_t range(const value_type& lo, const value_type& hi, Visit visit) const {
        auto lock = this->readLock();
        size_t visited = 0;
        auto [leaf, slot] = lowerPosition(lo);
        for (; leaf; leaf = leaf->m_next, slot = 0) {
            for (; slot < leaf->m_count; ++slot) {
                const Node& node = leaf->m_keys[slot];
                if (Compare()(hi, node.getValue())) return visited;
                visit(node);
                ++visited;
            }
        }
        return visited;
    }

    /// Iterador inverso al ultimo elemento.
    BackwardIterator rbegin() const {
        auto lock = this->readLock();
        return BackwardIterator::make(m_root);
    }
    /// Fin del recorrido inverso.
    BackwardIterator rend() const { return BackwardIterator(nullptr); }

    /// Numero de hojas.
    size_t leafCount() const {
        auto lock = this->readLock();
        size_t count = 0;
        for (PagePtr leaf = firstLeaf(); leaf && leaf->m_count; leaf = leaf->m_next)
            ++count;
        return count;
    }

    /// Imprime la lista de hojas: [a|b] <-> [c|d] <-> ...
    void PrintLeaves(std::ostream& os = std::cout) const {
        auto lock = this->readLock();
        std::string line, sep;
        for (PagePtr leaf = firstLeaf(); leaf && leaf->m_count; leaf = leaf->m_next) {
            line += sep + this->pageLabel(*leaf);
            sep = " <-> ";
        }
        PrintColored(os, "Hojas: " + (line.empty() ? std::string("(vacio)") : line), Color::Cyan);
    }

private:
    PagePtr firstLeaf() const {
        PagePtr leaf = m_root;
        while (leaf && !leaf->m_isLeaf) leaf = leaf->m_pChild[0];
        return leaf;
    }
};

template <typename Traits, template <typename> typename... Mixins>
auto BaseBPlusTree<Traits, Mixins...>::insertRec(PagePtr page, const value_type& value, Ref ref) -> Promotion {
    const size_t slot = page->template upperSlot<Compare>(value);

    if (page->m_isLeaf) {
        page->insertAt(slot, Node(value, ref));
        if (!page->overflowed()) return std::nullopt;
        return page->splitLeaf();
    }

    if (auto promoted = insertRec(page->m_pChild[slot], value, ref))
        page->insertAt(slot, promoted->first, promoted->second);

    if (!page->overflowed()) return std::nullopt;
    return page->splitHalf();
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBPlusTree<Traits, Mixins...>::insert(const value_type& value, Ref ref) {
    auto lock = this->writeLock();
    if (!m_root) m_root = new Page(m_order);

    // Si la raiz se parte, el arbol crece un nivel hacia arriba
    if (auto promoted = insertRec(m_root, value, ref)) {
        PagePtr top = new Page(m_order, false);
        top->m_pChild[0] = m_root;
        m_root->m_parent = top;
        top->insertAt(0, promoted->first, promoted->second);
        m_root = top;
    }
    ++m_size;
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBPlusTree<Traits, Mixins...>::removeImpl(const value_type& value, std::optional<Ref> ref) {
    auto lock = this->writeLock();

    // Se recorren los iguales por la lista de hojas hasta dar con el par pedido
    auto [leaf, slot] = lowerPosition(value);
    while (leaf) {
        if (slot == leaf->m_count) {
            leaf = leaf->m_next;
            slot = 0;
            continue;
        }
        const Node& node = leaf->m_keys[slot];
        if (Compare()(value, node.getValue())) leaf = nullptr;
        else if (!ref || node.getRef() == *ref) break;
        else ++slot;
    }
    if (!leaf)
        throw std::out_of_range("BPlusTree::remove: valor no encontrado");

    leaf->eraseAt(slot);
    --m_size;
    rebalance(leaf);
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBPlusTree<Traits, Mixins...>::mergeLeaves(PagePtr parent, size_t slot) {
    PagePtr left  = parent->m_pChild[slot];
    PagePtr right = parent->m_pChild[slot + 1];

    for (size_t j = 0; j < right->m_count; ++j)
        left->m_keys[left->m_count++] = right->m_keys[j];

    left->m_next = right->m_next;
    if (right->m_next) right->m_next->m_prev = left;

    right->m_count = 0;
    parent->eraseAt(slot);   // quita el separador y el puntero a la hoja derecha
    delete right;
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBPlusTree<Traits, Mixins...>::rebalance(PagePtr page) {
    while (page != m_root && page->deficient()) {
        PagePtr parent = page->m_parent;
        const size_t idx = parent->indexOf(page);
        PagePtr left  = idx > 0 ? parent->m_pChild[idx - 1] : nullptr;
        PagePtr right = idx < parent->m_count ? parent->m_pChild[idx + 1] : nullptr;

        if (page->m_isLeaf) {
            if (left && left->hasSpare()) {
                // Prestamo de la hoja izquierda: su ultimo elemento pasa al inicio
                page->insertAt(0, left->m_keys[--left->m_count]);
                parent->m_keys[idx - 1] = page->m_keys[0];
                break;
            }
            if (right && right->hasSpare()) {
                // Prestamo de la hoja derecha: su primer elemento pasa al final
                page->insertAt(page->m_count, right->eraseAt(0));
                parent->m_keys[idx] = right->m_keys[0];
                break;
            }
            mergeLeaves(parent, left ? idx - 1 : idx);
        } else {
            // Paginas internas: el separador del padre baja y otro sube
            if (left && left->hasSpare())        { parent->rotateFromLeft(idx);  break; }
            if (right && right->hasSpare())      { parent->rotateFromRight(idx); break; }
            parent->fuseWithNext(left ? idx - 1 : idx);
        }
        page = parent;
    }
    shrinkRoot();
}

template <typename Traits, template <typename> typename... Mixins>
void BaseBPlusTree<Traits, Mixins...>::shrinkRoot() {
    if (!m_root || m_root->m_count > 0) return;

    PagePtr old = m_root;
    m_root = old->m_isLeaf ? nullptr : std::exchange(old->m_pChild[0], nullptr);
    if (m_root) m_root->m_parent = nullptr;
    delete old;
}

template <typename Traits, template <typename> typename... Mixins>
bool BaseBPlusTree<Traits, Mixins...>::checkPage(PagePtr page, PagePtr parent, size_t depth,
                                                 const Node* low, const Node* high,
                                                 std::optional<size_t>& leafDepth,
                                                 std::vector<PagePtr>& leaves) const {
    if (!page || page->m_parent != parent || page->overflowed()) return false;
    if (parent ? page->deficient() : page->m_count == 0) return false;

    for (size_t i = 0; i < page->m_count; ++i) {
        const auto& key = page->m_keys[i].getValue();
        if (i > 0 && Compare()(key, page->m_keys[i - 1].getValue())) return false;
        if (low  && Compare()(key, low->getValue()))  return false;
        if (high && Compare()(high->getValue(), key)) return false;
    }

    if (page->m_isLeaf) {
        if (!leafDepth) leafDepth = depth;
        leaves.push_back(page);
        return *leafDepth == depth;
    }

    for (size_t i = 0; i <= page->m_count; ++i) {
        const Node* from = i > 0 ? &page->m_keys[i - 1] : low;
        const Node* to   = i < page->m_count ? &page->m_keys[i] : high;
        if (!checkPage(page->m_pChild[i], page, depth + 1, from, to, leafDepth, leaves))
            return false;
    }
    return true;
}

template <typename Traits, template <typename> typename... Mixins>
bool BaseBPlusTree<Traits, Mixins...>::checkInvariants() const {
    if (!m_root) return m_size == 0;

    std::optional<size_t> leafDepth;
    std::vector<PagePtr> leaves;
    if (!checkPage(m_root, nullptr, 0, nullptr, nullptr, leafDepth, leaves)) return false;

    // La lista de hojas debe coincidir con el orden del arbol
    size_t total = 0;
    for (size_t i = 0; i < leaves.size(); ++i) {
        PagePtr expectedPrev = i > 0 ? leaves[i - 1] : nullptr;
        PagePtr expectedNext = i + 1 < leaves.size() ? leaves[i + 1] : nullptr;
        if (leaves[i]->m_prev != expectedPrev || leaves[i]->m_next != expectedNext) return false;
        if (expectedNext && Compare()(expectedNext->m_keys[0].getValue(),
                                      leaves[i]->m_keys[leaves[i]->m_count - 1].getValue()))
            return false;
        total += leaves[i]->m_count;
    }
    return total == m_size;
}

template <typename T> using AscendingBPlusTree  = BPlusTree<BPlusTreeAscTraits<T>>;   ///< Arbol B+ ascendente.
template <typename T> using DescendingBPlusTree = BPlusTree<BPlusTreeDescTraits<T>>;  ///< Arbol B+ descendente.

#endif // __BPLUSTREE_H__
