#ifndef __RTREE_H__
#define __RTREE_H__

/**
 * @file rtree.h
 * @brief R-tree de Guttman (1984) en N dimensiones con split cuadratico o lineal.
 * @ingroup trees
 */

#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "GeneralNode.h"
#include "GeneralIterator.h"
#include "pagedtree.h"
#include "../utilities/binaryio.h"
#include "../utilities/geometry.h"

/**
 * @brief Pagina de un R-tree: hasta @c M entradas (rectangulo, Ref o hijo).
 * @ingroup trees
 *
 * Cada entrada es un GeneralNode<Box>:
 * - en una **hoja**, el rectangulo del objeto y su Ref;
 * - en una **pagina interna**, el MBR del hijo @c m_pChild[i] (la Ref no se usa).
 *
 * Los arreglos reservan una entrada extra para el desborde previo al split.
 * El nivel de una pagina es su altura sobre las hojas (las hojas tienen nivel 0).
 *
 * @tparam Box tipo de rectangulo (Rect<T, Dim>).
 */
template <typename Box>
class RTreePage {
public:
    using value_type = Box;                 ///< Rectangulo.
    using Node       = GeneralNode<Box>;    ///< Entrada (rectangulo, Ref).
    using PagePtr    = RTreePage*;          ///< Puntero a pagina.

    size_t   m_order  = 4;        ///< M: maximo de entradas.
    size_t   m_count  = 0;        ///< Entradas usadas.
    bool     m_isLeaf = true;     ///< true si es hoja.
    size_t   m_level  = 0;        ///< Altura sobre las hojas (0 = hoja).
    Node*    m_keys   = nullptr;  ///< Entradas (M + 1 slots).
    PagePtr* m_pChild = nullptr;  ///< Hijos de las entradas internas (M + 1 slots).
    PagePtr  m_parent = nullptr;  ///< Padre (nullptr en la raiz).

    /// Crea una pagina vacia de capacidad @p order en el nivel @p level.
    RTreePage(size_t order, bool leaf = true, size_t level = 0)
        : m_order(order), m_isLeaf(leaf), m_level(level),
          m_keys(new Node[order + 1]), m_pChild(new PagePtr[order + 1]()) {}

    RTreePage(const RTreePage&)            = delete;
    RTreePage& operator=(const RTreePage&) = delete;

    /// Libera recursivamente los hijos.
    ~RTreePage() {
        for (size_t i = 0; !m_isLeaf && i < m_count; ++i)
            delete m_pChild[i];
        delete[] m_pChild;
        delete[] m_keys;
    }

    /**
     * @brief m: minimo de entradas en una pagina que no es raiz.
     *
     * Se usa ceil(0.4 M), el valor que Beckmann et al. (1990) encontraron mejor,
     * acotado a M/2 como exige Guttman (para que un split de M + 1 entradas
     * siempre deje dos grupos validos). Ej.: M = 3 -> 1, M = 4 -> 2, M = 8 -> 4.
     */
    static size_t minFill(size_t order) {
        return std::max<size_t>(1, std::min(order / 2, (2 * order + 4) / 5));
    }
    /// m para esta pagina.
    size_t minEntries() const { return minFill(m_order); }
    /// true si tiene M + 1 entradas y debe partirse.
    bool   overflowed() const { return m_count > m_order; }

    /// true si es hoja.
    bool    isLeaf()        const { return m_isLeaf; }
    /// Numero de hijos: 0 en hojas, m_count en paginas internas.
    size_t  childCount()    const { return m_isLeaf ? 0 : m_count; }
    /// Hijo @p i.
    PagePtr child(size_t i) const { return m_pChild[i]; }

    /// MBR de todas las entradas de la pagina.
    Box mbr() const {
        Box box = m_keys[0].getValue();
        for (size_t i = 1; i < m_count; ++i) box.expand(m_keys[i].getValue());
        return box;
    }

    /// Agrega una entrada al final (y adopta a @p child si la pagina es interna).
    void append(const Node& entry, PagePtr child = nullptr) {
        m_keys[m_count]   = entry;
        m_pChild[m_count] = child;
        if (child) child->m_parent = this;
        ++m_count;
    }

    /// Quita la entrada @p slot sin liberar su hijo.
    void eraseEntry(size_t slot) {
        for (size_t j = slot; j + 1 < m_count; ++j) {
            m_keys[j]   = m_keys[j + 1];
            m_pChild[j] = m_pChild[j + 1];
        }
        m_pChild[--m_count] = nullptr;
    }

    /// Posicion de @p child entre las entradas (m_count si no esta).
    size_t indexOf(const RTreePage* child) const {
        size_t i = 0;
        while (i < m_count && m_pChild[i] != child) ++i;
        return i;
    }

    /// Copia profunda del subarbol.
    static PagePtr clone(const RTreePage* source, PagePtr parent) {
        if (!source) return nullptr;
        PagePtr copy = new RTreePage(source->m_order, source->m_isLeaf, source->m_level);
        copy->m_parent = parent;
        for (size_t j = 0; j < source->m_count; ++j)
            copy->append(source->m_keys[j], clone(source->m_pChild[j], copy));
        return copy;
    }

    /**
     * @brief Escribe el subarbol en preorden: hoja, nivel, cantidad, entradas y luego los hijos.
     * @ingroup persistence
     */
    void writeBinary(std::ostream& os) const {
        WriteBinary(os, static_cast<std::uint8_t>(m_isLeaf));
        WriteBinary(os, static_cast<std::uint64_t>(m_level));
        WriteBinary(os, static_cast<std::uint64_t>(m_count));
        for (size_t j = 0; j < m_count; ++j)
            WriteBinary(os, m_keys[j]);
        for (size_t j = 0; !m_isLeaf && j < m_count; ++j)
            m_pChild[j]->writeBinary(os);
    }

    /**
     * @brief Reconstruye un subarbol escrito con writeBinary().
     * @throws std::runtime_error si el archivo esta truncado o una pagina excede M.
     * @ingroup persistence
     */
    static PagePtr readBinary(std::istream& is, size_t order, PagePtr parent) {
        std::uint8_t  leaf  = 0;
        std::uint64_t level = 0, count = 0;
        ReadBinary(is, leaf);
        ReadBinary(is, level);
        ReadBinary(is, count);
        if (count > order)
            throw std::runtime_error("readBinary: pagina con mas entradas que M");

        PagePtr page = new RTreePage(order, leaf != 0, level);
        page->m_parent = parent;
        try {
            for (; page->m_count < count; ++page->m_count)
                ReadBinary(is, page->m_keys[page->m_count]);
            for (size_t j = 0; !page->m_isLeaf && j < page->m_count; ++j)
                page->m_pChild[j] = readBinary(is, order, page);
        } catch (...) {
            delete page;
            throw;
        }
        return page;
    }
};

/**
 * @brief Recorrido en profundidad por las entradas de las hojas de un R-tree.
 * @ingroup trees
 *
 * Un R-tree no tiene un orden natural: el recorrido sigue el orden de las
 * paginas (de izquierda a derecha).
 *
 * @tparam Page RTreePage.
 */
template <typename Page>
class RTreeIterator : public GeneralIterator<RTreeIterator<Page>, typename Page::Node> {
public:
    using Node    = typename Page::Node;              ///< Entrada.
    using PagePtr = Page*;                            ///< Puntero a pagina.
    using MySelf  = RTreeIterator<Page>;              ///< Este tipo.
    using Parent  = GeneralIterator<MySelf, Node>;    ///< Base CRTP.

private:
    PagePtr m_page = nullptr;
    size_t  m_slot = 0;

    void point(PagePtr page, size_t slot) {
        m_page = page;
        m_slot = slot;
        this->m_ptr = page ? &page->m_keys[slot] : nullptr;
    }

    static PagePtr leftmostLeaf(PagePtr page) {
        while (!page->m_isLeaf) page = page->m_pChild[0];
        return page;
    }

public:
    /// Iterador en la hoja @p page, posicion @p slot (nullptr = fin).
    explicit RTreeIterator(PagePtr page = nullptr, size_t slot = 0)
        : Parent(page ? &page->m_keys[slot] : nullptr), m_page(page), m_slot(slot) {}

    /// Primera entrada de la hoja mas a la izquierda.
    static MySelf make(PagePtr root) {
        if (!root || root->m_count == 0) return MySelf(nullptr);
        return MySelf(leftmostLeaf(root), 0);
    }

    /// Siguiente entrada: en la misma hoja o en la siguiente hoja del recorrido.
    MySelf& operator++() {
        if (!m_page) return *this;
        if (m_slot + 1 < m_page->m_count) {
            point(m_page, m_slot + 1);
            return *this;
        }
        for (PagePtr page = m_page; page->m_parent; page = page->m_parent) {
            PagePtr up = page->m_parent;
            const size_t idx = up->indexOf(page);
            if (idx + 1 < up->m_count) {
                point(leftmostLeaf(up->m_pChild[idx + 1]), 0);
                return *this;
            }
        }
        point(nullptr, 0);
        return *this;
    }
};

/**
 * @brief Utilidades comunes a las politicas de split.
 * @ingroup trees
 */
struct SplitCommon {
    /**
     * @brief Reparte las entradas en dos grupos a partir de dos semillas.
     *
     * Implementa los pasos QS2/QS3 de Guttman: si un grupo necesita todas las
     * entradas restantes para llegar a @p minFill, se le asignan todas; si no,
     * @p pickNext elige la siguiente entrada, que va al grupo cuyo MBR crece
     * menos (desempate: menor area, luego menos entradas).
     *
     * @return el grupo (0 o 1) de cada entrada.
     */
    template <typename Box, typename PickNext>
    static std::vector<std::uint8_t> distribute(const std::vector<Box>& boxes, size_t seedA, size_t seedB,
                                                size_t minFill, PickNext pickNext) {
        constexpr std::uint8_t kFree = 2;
        std::vector<std::uint8_t> group(boxes.size(), kFree);
        Box    cover[2] = {boxes[seedA], boxes[seedB]};
        size_t sizes[2] = {1, 1};
        group[seedA] = 0;
        group[seedB] = 1;
        size_t remaining = boxes.size() - 2;

        while (remaining > 0) {
            for (std::uint8_t g = 0; g < 2; ++g) {
                if (sizes[g] + remaining == minFill) {
                    for (auto& slot : group)
                        if (slot == kFree) slot = g;
                    return group;
                }
            }

            const size_t next = pickNext(group, cover);
            const double d0 = cover[0].enlargement(boxes[next]);
            const double d1 = cover[1].enlargement(boxes[next]);
            std::uint8_t g;
            if (d0 != d1)                             g = d0 < d1 ? 0 : 1;
            else if (cover[0].area() != cover[1].area()) g = cover[0].area() < cover[1].area() ? 0 : 1;
            else                                      g = sizes[0] <= sizes[1] ? 0 : 1;

            group[next] = g;
            cover[g].expand(boxes[next]);
            ++sizes[g];
            --remaining;
        }
        return group;
    }
};

/**
 * @brief Split cuadratico de Guttman: O(M^2) por split, buena calidad.
 * @ingroup trees
 *
 * - **PickSeeds**: el par de entradas que, juntas, desperdiciarian mas area
 *   (`area(J) - area(E1) - area(E2)`, con J el MBR de ambas).
 * - **PickNext**: la entrada con mayor diferencia de ampliacion entre los dos
 *   grupos, es decir, la que tiene una preferencia mas clara.
 */
struct QuadraticSplit {
    /// Nombre para mostrar en las demos.
    static constexpr const char* name = "cuadratico";

    /// Devuelve el grupo (0 o 1) de cada una de las M + 1 entradas.
    template <typename Box>
    static std::vector<std::uint8_t> partition(const std::vector<Box>& boxes, size_t minFill) {
        size_t seedA = 0, seedB = 1;
        double worst = -std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < boxes.size(); ++i) {
            for (size_t j = i + 1; j < boxes.size(); ++j) {
                const double waste = boxes[i].merged(boxes[j]).area() - boxes[i].area() - boxes[j].area();
                if (waste > worst) { worst = waste; seedA = i; seedB = j; }
            }
        }

        return SplitCommon::distribute(boxes, seedA, seedB, minFill,
            [&](const std::vector<std::uint8_t>& group, const Box* cover) {
                size_t best = 0;
                double preference = -1.0;
                for (size_t i = 0; i < boxes.size(); ++i) {
                    if (group[i] != 2) continue;
                    const double diff = std::abs(cover[0].enlargement(boxes[i]) - cover[1].enlargement(boxes[i]));
                    if (diff > preference) { preference = diff; best = i; }
                }
                return best;
            });
    }
};

/**
 * @brief Split lineal de Guttman: O(M * Dim) por split, mas rapido y de menor calidad.
 * @ingroup trees
 *
 * - **LinearPickSeeds**: en cada dimension se busca la entrada con el lado
 *   inferior mas alto y la del lado superior mas bajo; su separacion se
 *   normaliza por la extension total del conjunto en esa dimension y se toma
 *   el par mas separado.
 * - **PickNext**: cualquier entrada restante (en orden).
 */
struct LinearSplit {
    /// Nombre para mostrar en las demos.
    static constexpr const char* name = "lineal";

    /// Devuelve el grupo (0 o 1) de cada una de las M + 1 entradas.
    template <typename Box>
    static std::vector<std::uint8_t> partition(const std::vector<Box>& boxes, size_t minFill) {
        size_t seedA = 0, seedB = 1;
        double bestSeparation = -std::numeric_limits<double>::infinity();

        for (size_t d = 0; d < Box::dimension; ++d) {
            size_t highestLow = 0, lowestHigh = 0;
            double minLow = double(boxes[0].lo[d]), maxHigh = double(boxes[0].hi[d]);
            for (size_t i = 1; i < boxes.size(); ++i) {
                if (boxes[i].lo[d] > boxes[highestLow].lo[d]) highestLow = i;
                if (boxes[i].hi[d] < boxes[lowestHigh].hi[d]) lowestHigh = i;
                minLow  = std::min(minLow,  double(boxes[i].lo[d]));
                maxHigh = std::max(maxHigh, double(boxes[i].hi[d]));
            }
            if (highestLow == lowestHigh) continue;

            const double width = maxHigh - minLow;
            const double separation = double(boxes[highestLow].lo[d]) - double(boxes[lowestHigh].hi[d]);
            const double normalized = width > 0 ? separation / width : 0.0;
            if (normalized > bestSeparation) {
                bestSeparation = normalized;
                seedA = lowestHigh;
                seedB = highestLow;
            }
        }

        return SplitCommon::distribute(boxes, seedA, seedB, minFill,
            [](const std::vector<std::uint8_t>& group, const Box*) {
                size_t i = 0;
                while (group[i] != 2) ++i;
                return i;
            });
    }
};

/**
 * @brief Tipos estructurales del R-tree.
 * @ingroup trees
 *
 * @tparam T     tipo de coordenada.
 * @tparam Dim   numero de dimensiones.
 * @tparam Split politica de split (QuadraticSplit o LinearSplit).
 */
template <typename T, size_t Dim = 2, typename Split = QuadraticSplit>
struct RTreeTraits {
    using value_type      = Rect<T, Dim>;           ///< Clave: rectangulo.
    using Compare         = RectLess<T, Dim>;       ///< Orden auxiliar (solo demos/pruebas).
    using Page            = RTreePage<value_type>;  ///< Pagina.
    using Node            = typename Page::Node;    ///< Entrada (rectangulo, Ref).
    using ForwardIterator = RTreeIterator<Page>;    ///< Recorrido por hojas.
    using SplitPolicy     = Split;                  ///< Politica de split.
    static constexpr size_t dimension = Dim;        ///< Numero de dimensiones.
};

template <typename Traits, template <typename> typename... Mixins>
class BaseRTree;

/**
 * @brief R-tree con los mixins de solo recorrido.
 * @ingroup trees
 *
 * No incluye Applicable ni ReverseCallable: modificar un rectangulo en sitio
 * romperia los MBR de las paginas, y un R-tree no tiene orden inverso.
 */
template <typename Traits>
using RTree = BaseRTree<Traits, Callable, Searchable, Printable, Readable>;

/**
 * @brief R-tree (Guttman, 1984): indice espacial balanceado de rectangulos.
 * @ingroup trees
 *
 * Cada pagina (salvo la raiz) tiene entre @c m y @c M entradas; las paginas
 * internas guardan el MBR de cada hijo y todas las hojas estan al mismo nivel.
 *
 * **Insercion** (Insert, seccion 3.2 del articulo):
 * 1. *ChooseLeaf*: desde la raiz se baja por la entrada cuyo MBR necesita la
 *    menor ampliacion para cubrir el nuevo rectangulo (desempate: menor area).
 * 2. Se agrega la entrada; si la hoja desborda se parte con la politica
 *    @c Traits::SplitPolicy (cuadratica o lineal).
 * 3. *AdjustTree*: se ajustan los MBR hacia la raiz y se propagan los splits.
 * 4. Si la raiz se parte, el arbol crece un nivel.
 *
 * **Borrado**: *FindLeaf* y luego *CondenseTree*: las paginas que quedan con
 * menos de @c m entradas se eliminan y sus entradas se reinsertan en su nivel
 * original; si la raiz queda con un solo hijo, ese hijo pasa a ser la raiz.
 *
 * @tparam Traits RTreeTraits<T, Dim, Split>.
 * @tparam Mixins mixins de GeneralContainer.
 *
 * @invariant isValid(): MBR exactos, ocupacion entre m y M, niveles
 *            consistentes (hojas al mismo nivel) y punteros al padre.
 */
template <typename Traits, template <typename> typename... Mixins>
class BaseRTree : public BasePagedTree<Traits, Mixins...> {
public:
    using MySelf      = BaseRTree;                         ///< Este tipo.
    using Base        = BasePagedTree<Traits, Mixins...>;  ///< Base paginada.
    using typename Base::value_type;
    using typename Base::Node;
    using typename Base::ForwardIterator;
    using typename Base::Page;
    using typename Base::PagePtr;
    using Box         = value_type;                        ///< Rectangulo.
    using Point       = typename Box::Point;               ///< Punto.
    using SplitPolicy = typename Traits::SplitPolicy;      ///< Politica de split.
    /// Observador de splits: recibe el MBR de las dos paginas resultantes y su nivel.
    using SplitObserver = std::function<void(const Box&, const Box&, size_t level)>;

    static constexpr size_t kMinOrder     = 3;  ///< M minimo.
    static constexpr size_t kDefaultOrder = 4;  ///< M por defecto.

protected:
    using Base::m_root;
    using Base::m_size;
    using Base::m_order;

    size_t        m_splits = 0;   ///< Splits realizados (estadistica).
    SplitObserver m_onSplit;      ///< Observador de splits (opcional).

    /// Ajusta un orden menor que kMinOrder al minimo.
    static size_t fixOrder(size_t order) { return order < kMinOrder ? kMinOrder : order; }

    /// m para el orden actual.
    size_t minFillUnlocked() const { return Page::minFill(m_order); }

    /// ChooseLeaf generalizado: baja hasta una pagina del nivel @p level.
    PagePtr chooseSubtree(const Box& box, size_t level) const {
        PagePtr page = m_root;
        while (page->m_level > level) {
            size_t best = 0;
            double bestGrowth = std::numeric_limits<double>::infinity();
            double bestArea   = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < page->m_count; ++i) {
                const Box& mbr = page->m_keys[i].getValue();
                const double growth = mbr.enlargement(box);
                const double area   = mbr.area();
                if (growth < bestGrowth || (growth == bestGrowth && area < bestArea)) {
                    best = i;
                    bestGrowth = growth;
                    bestArea   = area;
                }
            }
            page = page->m_pChild[best];
        }
        return page;
    }

    /// Parte una pagina con M + 1 entradas; devuelve la nueva pagina hermana.
    PagePtr splitPage(PagePtr page) {
        std::vector<Node>    entries(page->m_keys, page->m_keys + page->m_count);
        std::vector<PagePtr> children(page->m_pChild, page->m_pChild + page->m_count);
        std::vector<Box>     boxes;
        boxes.reserve(entries.size());
        for (const Node& entry : entries) boxes.push_back(entry.getValue());

        const auto group = SplitPolicy::partition(boxes, minFillUnlocked());

        PagePtr sibling = new Page(m_order, page->m_isLeaf, page->m_level);
        sibling->m_parent = page->m_parent;
        page->m_count = 0;
        for (size_t i = 0; i < entries.size(); ++i) {
            page->m_pChild[i] = nullptr;
            (group[i] == 0 ? page : sibling)->append(entries[i], children[i]);
        }

        ++m_splits;
        if (m_onSplit) m_onSplit(page->mbr(), sibling->mbr(), page->m_level);
        return sibling;
    }

    /// AdjustTree: ajusta los MBR desde @p page hasta la raiz y propaga el split @p sibling.
    void adjustTree(PagePtr page, PagePtr sibling) {
        while (page != m_root) {
            PagePtr parent = page->m_parent;
            parent->m_keys[parent->indexOf(page)] = Node(page->mbr(), 0);

            PagePtr parentSibling = nullptr;
            if (sibling) {
                parent->append(Node(sibling->mbr(), 0), sibling);
                if (parent->overflowed()) parentSibling = splitPage(parent);
            }
            page    = parent;
            sibling = parentSibling;
        }

        // La raiz se partio: el arbol crece un nivel
        if (sibling) {
            PagePtr top = new Page(m_order, false, page->m_level + 1);
            top->append(Node(page->mbr(), 0), page);
            top->append(Node(sibling->mbr(), 0), sibling);
            m_root = top;
        }
    }

    /// Inserta una entrada (y su hijo, si es interna) en una pagina del nivel @p level.
    void insertEntry(const Node& entry, PagePtr child, size_t level) {
        PagePtr page = chooseSubtree(entry.getValue(), level);
        page->append(entry, child);
        adjustTree(page, page->overflowed() ? splitPage(page) : nullptr);
    }

    /// FindLeaf: ubica la hoja y la posicion de la entrada (box, ref).
    bool findLeaf(PagePtr page, const Box& box, std::optional<Ref> ref, PagePtr& leaf, size_t& slot) const {
        for (size_t i = 0; i < page->m_count; ++i) {
            const Node& entry = page->m_keys[i];
            if (page->m_isLeaf) {
                if (entry.getValue() == box && (!ref || entry.getRef() == *ref)) {
                    leaf = page;
                    slot = i;
                    return true;
                }
            } else if (entry.getValue().contains(box) && findLeaf(page->m_pChild[i], box, ref, leaf, slot)) {
                return true;
            }
        }
        return false;
    }

    /// CondenseTree: elimina paginas con menos de m entradas y reinserta sus entradas.
    void condenseTree(PagePtr leaf) {
        std::vector<PagePtr> eliminated;
        for (PagePtr page = leaf; page != m_root; ) {
            PagePtr parent = page->m_parent;
            const size_t idx = parent->indexOf(page);
            if (page->m_count < minFillUnlocked()) {
                parent->eraseEntry(idx);
                page->m_parent = nullptr;
                eliminated.push_back(page);
            } else {
                parent->m_keys[idx] = Node(page->mbr(), 0);
            }
            page = parent;
        }

        // Las entradas vuelven a su nivel original para que las hojas sigan al mismo nivel
        for (PagePtr page : eliminated) {
            for (size_t i = 0; i < page->m_count; ++i)
                insertEntry(page->m_keys[i], page->m_isLeaf ? nullptr : page->m_pChild[i], page->m_level);
            page->m_count = 0;  // los hijos ya fueron adoptados por otras paginas
            delete page;
        }

        // La raiz con un solo hijo cede su lugar; una raiz hoja vacia se libera
        if (m_root->m_count == 0) {
            delete m_root;
            m_root = nullptr;
        }
        while (m_root && !m_root->m_isLeaf && m_root->m_count == 1) {
            PagePtr old = m_root;
            m_root = old->m_pChild[0];
            m_root->m_parent = nullptr;
            old->m_count = 0;
            delete old;
        }
    }

    /// Delete: FindLeaf, quitar la entrada y CondenseTree; lanza std::out_of_range si no existe.
    void removeImpl(const Box& box, std::optional<Ref> ref) {
        auto lock = this->writeLock();
        PagePtr leaf = nullptr;
        size_t  slot = 0;
        if (!m_root || !findLeaf(m_root, box, ref, leaf, slot))
            throw std::out_of_range("RTree::remove: rectangulo no encontrado");
        leaf->eraseEntry(slot);
        --m_size;
        condenseTree(leaf);
    }

    /// Verifica ocupacion, niveles, padre y MBR exactos del subarbol de @p page.
    bool checkPage(PagePtr page, PagePtr parent, size_t& total) const {
        if (!page || page->m_parent != parent || page->m_count > m_order) return false;
        if (page->m_isLeaf != (page->m_level == 0)) return false;
        if (parent) {
            if (page->m_count < minFillUnlocked() || page->m_level + 1 != parent->m_level) return false;
        } else if (page->m_count < (page->m_isLeaf ? 1u : 2u)) {
            return false;
        }

        if (page->m_isLeaf) {
            total += page->m_count;
            return true;
        }
        for (size_t i = 0; i < page->m_count; ++i) {
            PagePtr child = page->m_pChild[i];
            if (!checkPage(child, page, total)) return false;
            if (!(page->m_keys[i].getValue() == child->mbr())) return false;  // MBR exacto
        }
        return true;
    }

    bool checkInvariants() const override {
        if (!m_root) return m_size == 0;
        size_t total = 0;
        return checkPage(m_root, nullptr, total) && total == m_size;
    }

    const char* binaryTag() const override { return "RTR1"; }

    /// Search generico: poda por solapamiento con la ventana y visita las hojas que cumplen @p match.
    template <typename Match, typename Visit>
    static size_t visitMatches(PagePtr page, Match match, Visit& visit) {
        if (!page) return 0;
        size_t visited = 0;
        for (size_t i = 0; i < page->m_count; ++i) {
            const Node& entry = page->m_keys[i];
            if (!entry.getValue().overlaps(match.window)) continue;  // poda por MBR
            if (!page->m_isLeaf) {
                visited += visitMatches(page->m_pChild[i], match, visit);
            } else if (match(entry.getValue())) {
                visit(entry);
                ++visited;
            }
        }
        return visited;
    }

    /// Criterio de search(): el rectangulo se solapa con la ventana.
    struct OverlapMatch {
        Box window;  ///< Ventana de consulta.
        /// true si @p box se solapa con la ventana.
        bool operator()(const Box& box) const { return box.overlaps(window); }
    };

    /// Criterio de contained(): el rectangulo esta dentro de la ventana.
    struct ContainedMatch {
        Box window;  ///< Ventana de consulta.
        /// true si @p box queda dentro de la ventana.
        bool operator()(const Box& box) const { return window.contains(box); }
    };

public:
    /// Crea un R-tree vacio con M = @p order (minimo kMinOrder).
    explicit BaseRTree(size_t order = kDefaultOrder) : ContainerCore<Traits>(), Base(fixOrder(order)) {}
    /// Copia profunda: conserva la forma de @p another.
    BaseRTree(const BaseRTree& another) : ContainerCore<Traits>(), Base(another) { this->copyFrom(another); }
    /// Toma las paginas de @p another, que queda vacio.
    BaseRTree(BaseRTree&& another) noexcept : ContainerCore<Traits>(), Base(another) { this->moveFrom(another); }
    /// Inserta cada par (rectangulo, Ref).
    BaseRTree(std::initializer_list<std::pair<Box, Ref>> values, size_t order = kDefaultOrder)
        : ContainerCore<Traits>(), Base(fixOrder(order)) {
        for (const auto& value : values)
            insert(value.first, value.second);
    }

    /// Copia profunda.
    BaseRTree& operator=(const BaseRTree& another) { this->copyFrom(another); return *this; }
    /// Movimiento.
    BaseRTree& operator=(BaseRTree&& another) noexcept { this->moveFrom(another); return *this; }

    ~BaseRTree() override = default;

    /**
     * @brief Inserta el rectangulo @p box con la referencia @p ref (algoritmo Insert).
     * @complexity O(M log_m n) mas el costo del split (O(M^2) cuadratico, O(M Dim) lineal).
     */
    void insert(const Box& box, Ref ref) {
        auto lock = this->writeLock();
        if (!m_root) m_root = new Page(m_order, true, 0);
        insertEntry(Node(box, ref), nullptr, 0);
        ++m_size;
    }

    /// Igual que insert(); requerido por ContainerCore.
    void push_back(const value_type& value, Ref ref) override { insert(value, ref); }

    /**
     * @brief Elimina una entrada con el rectangulo @p box (algoritmo Delete).
     * @throws std::out_of_range si no existe.
     */
    void remove(const Box& box) { removeImpl(box, std::nullopt); }

    /**
     * @brief Elimina exactamente la entrada (box, ref).
     * @throws std::out_of_range si no existe.
     */
    void remove(const Box& box, Ref ref) { removeImpl(box, ref); }

    /**
     * @brief Visita las entradas cuyo rectangulo se solapa con @p window (algoritmo Search).
     *
     * Mantiene el lock de lector durante la busqueda. @p visit no debe
     * modificar el arbol.
     *
     * @param window ventana de consulta.
     * @param visit  funcion `visit(const Node&)`.
     * @return el numero de entradas visitadas.
     * @complexity O(log_m n) en el mejor caso; sin garantia de peor caso porque
     *             varios subarboles pueden solaparse con la ventana.
     */
    template <typename Visit>
    size_t search(const Box& window, Visit visit) const {
        auto lock = this->readLock();
        return visitMatches(m_root, OverlapMatch{window}, visit);
    }

    /// Visita las entradas completamente contenidas en @p window.
    template <typename Visit>
    size_t contained(const Box& window, Visit visit) const {
        auto lock = this->readLock();
        return visitMatches(m_root, ContainedMatch{window}, visit);
    }

    /// Visita las entradas que contienen al punto @p p.
    template <typename Visit>
    size_t searchPoint(const Point& p, Visit visit) const { return search(Box::point(p), visit); }

    /// Entradas que se solapan con @p window, en un vector.
    std::vector<Node> query(const Box& window) const {
        std::vector<Node> found;
        search(window, [&](const Node& node) { found.push_back(node); });
        return found;
    }

    /// m: minimo de entradas por pagina (salvo la raiz).
    size_t minFill() const { return Page::minFill(m_order); }

    /// Numero de splits realizados desde la creacion.
    size_t splitCount() const {
        auto lock = this->readLock();
        return m_splits;
    }

    /**
     * @brief Registra un observador que se llama en cada split.
     *
     * Se invoca con el lock de escritor tomado: no debe acceder al arbol.
     */
    void setSplitObserver(SplitObserver observer) {
        auto lock = this->writeLock();
        m_onSplit = std::move(observer);
    }

    /// MBR de todo el arbol (std::nullopt si esta vacio).
    std::optional<Box> bounds() const {
        auto lock = this->readLock();
        if (!m_root || m_root->m_count == 0) return std::nullopt;
        return m_root->mbr();
    }

    /**
     * @brief Suma de las areas de los MBR de las paginas internas.
     *
     * Es una medida de calidad: cuanto menor, menos solapamiento y espacio
     * muerto, y mas eficiente la busqueda.
     */
    double coverage() const {
        auto lock = this->readLock();
        double total = 0.0;
        this->visitInternal(m_root, total);
        return total;
    }

    /// En hojas muestra las Ref (\#id); en paginas internas el MBR de cada hijo.
    std::string pageLabel(const Page& page) const override {
        std::string label = "[";
        for (size_t i = 0; i < page.m_count; ++i) {
            label += i ? "|" : "";
            label += page.m_isLeaf ? "#" + std::to_string(page.m_keys[i].getRef())
                                   : this->nodeLabel(page.m_keys[i]);
        }
        return label + "]";
    }

private:
    static void visitInternal(PagePtr page, double& total) {
        if (!page || page->m_isLeaf) return;
        for (size_t i = 0; i < page->m_count; ++i) {
            total += page->m_keys[i].getValue().area();
            visitInternal(page->m_pChild[i], total);
        }
    }
};

/// R-tree 2D de coordenadas double con split cuadratico. @ingroup trees
template <typename T = double, size_t Dim = 2>
using QuadraticRTree = RTree<RTreeTraits<T, Dim, QuadraticSplit>>;

/// R-tree con split lineal. @ingroup trees
template <typename T = double, size_t Dim = 2>
using LinearRTree = RTree<RTreeTraits<T, Dim, LinearSplit>>;

#endif // __RTREE_H__
