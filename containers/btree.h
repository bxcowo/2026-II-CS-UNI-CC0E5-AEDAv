#ifndef __BTREE_H__
#define __BTREE_H__
#include "GeneralNode.h"
#include "GeneralIterator.h"
#include "GeneralContainer.h"
#include "mixins.h"
#include "../utilities/printcolored.h"

#include <initializer_list>
#include <optional>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Pagina de un arbol B de orden m: hasta m-1 claves y m hijos.
// Los arreglos reservan una clave (y un hijo) extra para que la pagina
// pueda desbordarse un momento antes de partirse.
template <typename T>
class BTreePage {
public:
    using value_type = T;
    using Node       = GeneralNode<T>;
    using PagePtr    = BTreePage*;

    size_t   m_order  = 3;
    size_t   m_count  = 0;       // claves usadas
    bool     m_isLeaf = true;
    Node*    m_keys   = nullptr;
    PagePtr* m_pChild = nullptr;
    PagePtr  m_parent = nullptr;

    BTreePage(size_t order, bool leaf = true) : m_order(order), m_isLeaf(leaf), m_keys(new Node[order]), m_pChild(new PagePtr[order + 1]()) {}

    BTreePage(const BTreePage&)            = delete;
    BTreePage& operator=(const BTreePage&) = delete;

    ~BTreePage() {
        for (size_t i = 0; !m_isLeaf && i <= m_count; ++i)
            delete m_pChild[i];
        delete[] m_pChild;
        delete[] m_keys;
    }

    size_t minKeys()    const { return (m_order + 1) / 2 - 1; }
    bool   overflowed() const { return m_count >= m_order; }
    bool   deficient()  const { return m_count < minKeys(); }
    bool   hasSpare()   const { return m_count > minKeys(); }

    // Primer slot cuya clave no es menor que value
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

    // Primer slot cuya clave va despues de value (los iguales quedan antes,
    // asi los duplicados conservan su orden de llegada)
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

    size_t indexOf(const BTreePage* child) const {
        size_t i = 0;
        while (i <= m_count && m_pChild[i] != child) ++i;
        return i;
    }

    // Inserta la clave en 'slot' y 'right' como su hijo derecho
    void insertAt(size_t slot, const Node& node, PagePtr right = nullptr) {
        for (size_t j = m_count; j > slot; --j)
            m_keys[j] = m_keys[j - 1];
        for (size_t j = m_count + 1; j > slot + 1; --j)
            m_pChild[j] = m_pChild[j - 1];

        m_keys[slot]       = node;
        m_pChild[slot + 1] = right;
        if (right) right->m_parent = this;
        ++m_count;
    }

    // Quita la clave de 'slot' junto con su hijo derecho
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

    // La pagina se parte a si misma: se queda con la mitad izquierda y
    // devuelve la mediana que sube junto con la nueva pagina derecha
    std::pair<Node, PagePtr> splitHalf() {
        const size_t mid = m_count / 2;
        PagePtr sibling  = new BTreePage(m_order, m_isLeaf);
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

    // El hijo 'slot' toma una clave de su hermano izquierdo (rotacion a la derecha)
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

    // El hijo 'slot' toma una clave de su hermano derecho (rotacion a la izquierda)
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

    // Une el hijo 'slot', la clave separadora y el hijo 'slot + 1'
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

    // Copia profunda del subarbol
    static PagePtr clone(const BTreePage* source, PagePtr parent) {
        if (!source) return nullptr;
        PagePtr copy  = new BTreePage(source->m_order, source->m_isLeaf);
        copy->m_parent = parent;
        copy->m_count  = source->m_count;

        for (size_t j = 0; j < source->m_count; ++j)
            copy->m_keys[j] = source->m_keys[j];
        for (size_t j = 0; !source->m_isLeaf && j <= source->m_count; ++j)
            copy->m_pChild[j] = clone(source->m_pChild[j], copy);
        return copy;
    }
};

// Recorrido en orden (o en orden inverso) usando los punteros al padre
template <typename Page, bool Reverse>
class BTreeIterator : public GeneralIterator<BTreeIterator<Page, Reverse>, typename Page::Node> {
public:
    using Node    = typename Page::Node;
    using PagePtr = Page*;
    using MySelf  = BTreeIterator<Page, Reverse>;
    using Parent  = GeneralIterator<MySelf, Node>;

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
    explicit BTreeIterator(PagePtr page = nullptr, size_t slot = 0) : Parent(page ? &page->m_keys[slot] : nullptr), m_page(page), m_slot(slot) {}

    static MySelf make(PagePtr root) {
        if (!root || root->m_count == 0) return MySelf(nullptr);
        PagePtr leaf = edgeLeaf(root);
        return MySelf(leaf, edgeSlot(leaf));
    }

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

template <typename T>
struct BTreeTraits {
    using Page             = BTreePage<T>;
    using Node             = typename Page::Node;
    using ForwardIterator  = BTreeIterator<Page, false>;
    using BackwardIterator = BTreeIterator<Page, true>;
};

template <typename T>
struct BTreeAscTraits : public AscendingTraits<T>, public BTreeTraits<T> {};

template <typename T>
struct BTreeDescTraits : public DescendingTraits<T>, public BTreeTraits<T> {};

template <typename Traits, template <typename> typename... Mixins>
class BaseBTree;

template <typename Traits>
using BTree = BaseBTree<Traits, Callable, Applicable, Searchable, ReverseCallable, Printable, Readable>;

template <typename Traits, template <typename> typename... Mixins>
class BaseBTree : public GeneralContainer<Traits, Mixins...> {
public:
    using MySelf           = BaseBTree;
    using Parent           = GeneralContainer<Traits, Mixins...>;
    using typename Parent::value_type;
    using typename Parent::Node;
    using typename Parent::ForwardIterator;
    using BackwardIterator = typename Traits::BackwardIterator;
    using Compare          = typename Traits::Compare;
    using Page             = typename Traits::Page;
    using PagePtr          = Page*;
    using Promotion        = std::optional<std::pair<Node, PagePtr>>;

    static constexpr size_t kMinOrder = 3;

protected:
    using Parent::m_mutex;
    PagePtr m_root  = nullptr;
    size_t  m_size  = 0;
    size_t  m_order = kMinOrder;

private:
    static size_t fixOrder(size_t order) { return order < kMinOrder ? kMinOrder : order; }

    Promotion insertRec(PagePtr page, const value_type& value, Ref ref);
    bool eraseRec(PagePtr page, const value_type& value, std::optional<Ref> ref);
    Node popMin(PagePtr page);
    void repairChild(PagePtr parent, size_t slot);
    void shrinkRoot();
    void removeImpl(const value_type& value, std::optional<Ref> ref);
    bool checkPage(PagePtr page, PagePtr parent, size_t depth, const Node* low, const Node* high,
                   std::optional<size_t>& leafDepth, size_t& total) const;

    static constexpr const char* kKeySeparator  = "|";
    static constexpr const char* kPageSeparator = "  ";

public:
    explicit BaseBTree(size_t order = kMinOrder) : m_order(fixOrder(order)) {}
    BaseBTree(const BaseBTree& another);
    BaseBTree(BaseBTree&& another) noexcept;
    BaseBTree(std::initializer_list<std::pair<value_type, Ref>> values, size_t order = kMinOrder);

    BaseBTree& operator=(const BaseBTree& another);
    BaseBTree& operator=(BaseBTree&& another) noexcept;

    virtual ~BaseBTree();

    void insert(const value_type& value, Ref ref);

    void push_back(const value_type& value, Ref ref) override {
        insert(value, ref);
    }

    // Elimina la primera ocurrencia de value (en orden)
    void remove(const value_type& value) { removeImpl(value, std::nullopt); }
    // Elimina exactamente el par (value, ref): util con valores duplicados
    void remove(const value_type& value, Ref ref) { removeImpl(value, ref); }

    void clear() override;

    size_t size() const {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return m_size;
    }

    bool empty() const override {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return m_size == 0;
    }

    size_t order() const { return m_order; }

    auto acquireLock() const {
        return std::unique_lock<std::recursive_mutex>(m_mutex);
    }

    PagePtr GetRoot() const {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return m_root;
    }

    // Numero de niveles (todas las hojas estan a la misma profundidad)
    size_t height() const {
        auto lock = acquireLock();
        size_t levels = 0;
        for (PagePtr page = m_root; page; page = page->m_isLeaf ? nullptr : page->m_pChild[0])
            ++levels;
        return levels;
    }

    // Verifica las propiedades del arbol B: orden de las claves, ocupacion
    // de cada pagina, hojas al mismo nivel y punteros al padre
    bool isValid() const {
        auto lock = acquireLock();
        if (!m_root) return m_size == 0;
        std::optional<size_t> leafDepth;
        size_t total = 0;
        return checkPage(m_root, nullptr, 0, nullptr, nullptr, leafDepth, total) && total == m_size;
    }

    ForwardIterator begin() const override {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return ForwardIterator::make(m_root);
    }
    ForwardIterator end() const override { return ForwardIterator(nullptr); }

    BackwardIterator rbegin() const {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        return BackwardIterator::make(m_root);
    }
    BackwardIterator rend() const { return BackwardIterator(nullptr); }

    // Etiqueta de cada clave en PrintVertical
    virtual std::string nodeLabel(const Node& node) const {
        std::ostringstream text;
        text << node.getValue();
        return text.str();
    }

    // Un nivel por linea, centrado y con un color por nivel: [a|b]  [c]  ...
    void PrintVertical(std::ostream& os = std::cout) const {
        static const Color kLevelColors[] = {
            Color::Red, Color::Green, Color::Yellow,
            Color::Blue, Color::Magenta, Color::Cyan
        };

        auto lock = acquireLock();
        if (!m_root) return;

        std::vector<std::string> lines;
        std::vector<PagePtr> level{m_root};

        while (!level.empty()) {
            std::vector<PagePtr> below;
            std::string line, sep;

            for (PagePtr page : level) {
                line += sep + "[";
                for (size_t i = 0; i < page->m_count; ++i)
                    line += (i ? kKeySeparator : "") + nodeLabel(page->m_keys[i]);
                line += "]";
                sep = kPageSeparator;

                for (size_t i = 0; !page->m_isLeaf && i <= page->m_count; ++i)
                    below.push_back(page->m_pChild[i]);
            }

            lines.push_back(line);
            level = std::move(below);
        }

        const size_t width = lines.back().size();
        for (size_t row = 0; row < lines.size(); ++row) {
            const std::string pad((width - std::min(width, lines[row].size())) / 2, ' ');
            PrintColored(os, pad + lines[row], kLevelColors[row % 6]);
        }
    }

    // Por niveles: al releer el archivo los primeros insertados quedan arriba
    void save(std::ostream& os) const {
        auto lock = acquireLock();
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

    friend std::ostream& operator<<(std::ostream& os, const BaseBTree& tree) {
        tree.save(os);
        return os;
    }
};

template <typename Traits, template <typename> typename... Mixins>
BaseBTree<Traits, Mixins...>::BaseBTree(const BaseBTree& another)
    : ContainerCore<Traits>(), GeneralContainer<Traits, Mixins...>() {
    *this = another;
}

template <typename Traits, template <typename> typename... Mixins>
BaseBTree<Traits, Mixins...>::BaseBTree(BaseBTree&& another) noexcept
    : ContainerCore<Traits>(), GeneralContainer<Traits, Mixins...>() {
    *this = std::move(another);
}

template <typename Traits, template <typename> typename... Mixins>
BaseBTree<Traits, Mixins...>::BaseBTree(std::initializer_list<std::pair<value_type, Ref>> values, size_t order)
    : ContainerCore<Traits>(), GeneralContainer<Traits, Mixins...>(), m_order(fixOrder(order)) {
    for (const auto& value : values)
        push_back(value.first, value.second);
}

template <typename Traits, template <typename> typename... Mixins>
BaseBTree<Traits, Mixins...>::~BaseBTree() {
    clear();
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
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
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
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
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

template <typename Traits, template <typename> typename... Mixins>
void BaseBTree<Traits, Mixins...>::clear() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    delete m_root;
    m_root = nullptr;
    m_size = 0;
}

template <typename Traits, template <typename> typename... Mixins>
auto BaseBTree<Traits, Mixins...>::operator=(const BaseBTree& another) -> BaseBTree& {
    if (this == &another) return *this;

    std::scoped_lock lock(m_mutex, another.m_mutex);
    clear();

    // Se clonan las paginas: la copia conserva la misma forma y orden
    m_order = another.m_order;
    m_root  = Page::clone(another.m_root, nullptr);
    m_size  = another.m_size;
    return *this;
}

template <typename Traits, template <typename> typename... Mixins>
auto BaseBTree<Traits, Mixins...>::operator=(BaseBTree&& another) noexcept -> BaseBTree& {
    this->move_from(another, [&] {
        m_order = another.m_order;
        m_root  = std::exchange(another.m_root, nullptr);
        m_size  = std::exchange(another.m_size, 0);
    });
    return *this;
}

template <typename T> using AscendingBTree  = BTree<BTreeAscTraits<T>>;
template <typename T> using DescendingBTree = BTree<BTreeDescTraits<T>>;

#endif // __BTREE_H__
