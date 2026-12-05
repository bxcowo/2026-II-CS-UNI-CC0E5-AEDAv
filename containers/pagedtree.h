#ifndef __PAGEDTREE_H__
#define __PAGEDTREE_H__

/**
 * @file pagedtree.h
 * @brief Base comun de los arboles paginados: B, B+ y R.
 * @ingroup trees
 */

#include <array>
#include <atomic>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "GeneralContainer.h"
#include "mixins.h"
#include "../utilities/binaryio.h"
#include "../utilities/printcolored.h"

/**
 * @defgroup trees Arboles paginados
 * @brief Arbol B, arbol B+ y R-tree construidos sobre BasePagedTree.
 */

/**
 * @brief Requisitos minimos de una pagina para usarse en BasePagedTree.
 * @ingroup trees
 *
 * La pagina expone sus entradas en @c m_keys (@c m_count usadas), su padre en
 * @c m_parent y sus hijos con childCount() y child(). Ademas sabe copiarse y
 * serializarse en binario.
 */
template <typename Page>
concept PagedNode = requires(Page page, const Page cpage, std::ostream& os, std::istream& is) {
    { cpage.isLeaf() }      -> std::convertible_to<bool>;
    { cpage.childCount() }  -> std::convertible_to<size_t>;
    { cpage.child(0) }      -> std::convertible_to<Page*>;
    { cpage.m_count }       -> std::convertible_to<size_t>;
    page.m_keys[0];
    page.m_parent;
    cpage.writeBinary(os);
    { Page::readBinary(is, size_t{}, static_cast<Page*>(nullptr)) } -> std::same_as<Page*>;
    { Page::clone(&cpage, static_cast<Page*>(nullptr)) }           -> std::same_as<Page*>;
};

/**
 * @brief Base de los arboles paginados: estado, sincronizacion, persistencia y visualizacion.
 * @ingroup trees
 *
 * Concentra lo que no depende del algoritmo de cada arbol:
 * - la raiz, el numero de elementos y el orden;
 * - la sincronizacion lectores/escritor;
 * - la persistencia binaria en preorden (conserva la forma exacta del arbol);
 * - la impresion por niveles (PrintVertical) y el recorrido de paginas
 *   (forEachPage) que usa el visor VTK.
 *
 * ### Concurrencia
 * Hay dos mutex:
 * - @c m_mutex (recursivo, heredado de ContainerCore), que los mixins toman
 *   mientras recorren el contenedor;
 * - @c m_rw (`std::shared_mutex`), que distingue lectores de escritores.
 *
 * Los **lectores** (size, find, range, search, save, ...) toman solo un
 * `shared_lock` sobre @c m_rw, asi que varios pueden ejecutarse a la vez.
 * Los **escritores** (insert, remove, clear, loadBinary, asignaciones) toman
 * primero @c m_mutex y luego un `unique_lock` sobre @c m_rw. El orden es
 * siempre @c m_mutex -> @c m_rw, por lo que no hay interbloqueos, y un
 * recorrido de un mixin (que tiene @c m_mutex) impide que un escritor
 * modifique el arbol a mitad del recorrido.
 *
 * **Preferencia de escritores.** El `std::shared_mutex` de glibc favorece a
 * los lectores: con lectores continuos, un escritor podria esperar
 * indefinidamente (inanicion). Por eso el escritor anuncia que espera en
 * @c m_writersWaiting y los lectores nuevos aguardan (con `atomic::wait`) a que
 * ese escritor tome el lock antes de pedir el suyo.
 *
 * @c m_rw no es recursivo: dentro de un metodo que ya tiene el lock se usan las
 * versiones sin lock (checkInvariants(), clearUnlocked(), ...). Por la
 * preferencia de escritores, un hilo tampoco debe pedir un segundo lock de
 * lector mientras ya tiene uno.
 *
 * ### Persistencia binaria
 * Cabecera: etiqueta de 4 bytes (binaryTag()), version, orden, numero de
 * elementos y `sizeof(value_type)`; despues las paginas en preorden.
 *
 * @tparam Traits traits del arbol; debe definir @c Page (que cumpla PagedNode),
 *                @c Node, @c ForwardIterator y @c value_type.
 * @tparam Mixins mixins de GeneralContainer.
 */
template <typename Traits, template <typename> typename... Mixins>
class BasePagedTree : public GeneralContainer<Traits, Mixins...> {
public:
    using Parent     = GeneralContainer<Traits, Mixins...>;   ///< Contenedor general.
    using typename Parent::value_type;
    using typename Parent::Node;
    using typename Parent::ForwardIterator;
    using Page       = typename Traits::Page;                 ///< Tipo de pagina.
    using PagePtr    = Page*;                                 ///< Puntero a pagina.
    using ReadLock   = std::shared_lock<std::shared_mutex>;   ///< Lock de lector.

    static_assert(PagedNode<Page>, "Traits::Page no cumple el concepto PagedNode");

    /// Version del formato binario.
    static constexpr std::uint32_t kBinaryVersion = 1;

    /// Lock de escritor: primero el mutex recursivo y luego el exclusivo.
    struct WriteLock {
        std::unique_lock<std::recursive_mutex> core;  ///< m_mutex de ContainerCore.
        std::unique_lock<std::shared_mutex>    rw;    ///< m_rw en modo exclusivo.
    };

protected:
    using Parent::m_mutex;
    PagePtr m_root  = nullptr;            ///< Raiz (nullptr si esta vacio).
    size_t  m_size  = 0;                  ///< Numero de elementos.
    size_t  m_order = 3;                  ///< Orden (maximo de hijos o de entradas).
    mutable std::shared_mutex m_rw;       ///< Lectores/escritor.
    mutable std::atomic<int>  m_writersWaiting{0};  ///< Escritores esperando m_rw.

    /// @param order orden ya validado por el arbol concreto.
    explicit BasePagedTree(size_t order) : m_order(order) {}

    /// La copia de la base solo copia el orden; el contenido lo copia copyFrom().
    BasePagedTree(const BasePagedTree& another) : ContainerCore<Traits>(), Parent(), m_order(another.m_order) {}

    BasePagedTree& operator=(const BasePagedTree&) = delete;

    /// Toma el lock de lector; antes cede el paso a un escritor que este esperando.
    ReadLock readLock() const {
        for (int waiting; (waiting = m_writersWaiting.load()) > 0; )
            m_writersWaiting.wait(waiting);
        return ReadLock(m_rw);
    }

    /// Toma el lock de escritor (m_mutex y luego m_rw) con preferencia sobre lectores nuevos.
    WriteLock writeLock() const {
        std::unique_lock core(m_mutex);
        m_writersWaiting.fetch_add(1);
        std::unique_lock rw(m_rw);
        if (m_writersWaiting.fetch_sub(1) == 1)
            m_writersWaiting.notify_all();
        return WriteLock{std::move(core), std::move(rw)};
    }

    /// Libera todas las paginas. Requiere el lock de escritor.
    void clearUnlocked() {
        delete m_root;
        m_root = nullptr;
        m_size = 0;
    }

    /**
     * @brief Ajuste posterior a clonar o cargar las paginas.
     *
     * El arbol B+ lo usa para reconstruir la lista enlazada de hojas.
     * Se llama con el lock de escritor tomado.
     */
    virtual void afterRebuild() {}

    /// Verifica las invariantes del arbol. Se llama con algun lock tomado.
    virtual bool checkInvariants() const = 0;

    /// Etiqueta de 4 caracteres que identifica el tipo de arbol en el archivo binario.
    virtual const char* binaryTag() const = 0;

    /**
     * @brief Copia profunda de @p another: la copia conserva la misma forma.
     * @complexity O(n)
     */
    void copyFrom(const BasePagedTree& another) {
        if (this == &another) return;
        std::scoped_lock core(m_mutex, another.m_mutex);
        std::unique_lock mine(m_rw);
        ReadLock         theirs(another.m_rw);

        clearUnlocked();
        m_order = another.m_order;
        m_root  = Page::clone(another.m_root, nullptr);
        m_size  = another.m_size;
        afterRebuild();
    }

    /**
     * @brief Toma las paginas de @p another, que queda vacio.
     * @complexity O(1) mas el clear() de este arbol.
     */
    void moveFrom(BasePagedTree& another) noexcept {
        if (this == &another) return;
        std::scoped_lock core(m_mutex, another.m_mutex);
        std::scoped_lock rw(m_rw, another.m_rw);

        clearUnlocked();
        m_order = another.m_order;
        m_root  = std::exchange(another.m_root, nullptr);
        m_size  = std::exchange(another.m_size, 0);
    }

public:
    /// Libera las paginas.
    virtual ~BasePagedTree() { delete m_root; }

    /// Vacia el arbol.
    void clear() override {
        auto lock = writeLock();
        clearUnlocked();
    }

    /// Numero de elementos.
    size_t size() const {
        auto lock = readLock();
        return m_size;
    }

    /// true si no hay elementos.
    bool empty() const override {
        auto lock = readLock();
        return m_size == 0;
    }

    /// Orden del arbol.
    size_t order() const { return m_order; }

    /**
     * @brief Toma el lock de escritor y lo devuelve.
     *
     * Se mantiene por compatibilidad: mientras el objeto devuelto viva, ningun
     * otro hilo puede leer ni modificar el arbol.
     */
    auto acquireLock() const { return writeLock(); }

    /// Raiz (para inspeccion; no la modifique sin acquireLock()).
    PagePtr GetRoot() const {
        auto lock = readLock();
        return m_root;
    }

    /**
     * @brief Numero de niveles: todas las hojas estan a la misma profundidad.
     * @complexity O(altura)
     */
    size_t height() const {
        auto lock = readLock();
        size_t levels = 0;
        for (PagePtr page = m_root; page; page = page->isLeaf() ? nullptr : page->child(0))
            ++levels;
        return levels;
    }

    /// Verifica las invariantes del arbol (ver checkInvariants() de cada arbol).
    bool isValid() const {
        auto lock = readLock();
        return checkInvariants();
    }

    /// Iterador al primer elemento.
    ForwardIterator begin() const override {
        auto lock = readLock();
        return ForwardIterator::make(m_root);
    }

    /// Iterador de fin.
    ForwardIterator end() const override { return ForwardIterator(nullptr); }

    /// Texto de un elemento en PrintVertical y en el visor VTK.
    virtual std::string nodeLabel(const Node& node) const {
        std::ostringstream text;
        text << node.getValue();
        return text.str();
    }

    /// Texto de una pagina: sus entradas separadas por '|' y entre corchetes.
    virtual std::string pageLabel(const Page& page) const {
        std::string label = "[";
        for (size_t i = 0; i < page.m_count; ++i)
            label += (i ? "|" : "") + nodeLabel(page.m_keys[i]);
        return label + "]";
    }

    /**
     * @brief Recorre las paginas en preorden con el lock de lector tomado.
     * @param visit funcion `visit(const Page&, size_t depth, const Page* parent)`.
     *
     * El callback no debe modificar el arbol ni llamar metodos de escritura.
     */
    template <typename Visit>
    void forEachPage(Visit visit) const {
        auto lock = readLock();
        visitPages(m_root, 0, nullptr, visit);
    }

    /// Un nivel por linea, centrado y con un color por nivel: [a|b]  [c]  ...
    void PrintVertical(std::ostream& os = std::cout) const {
        static const Color kLevelColors[] = {
            Color::Red, Color::Green, Color::Yellow,
            Color::Blue, Color::Magenta, Color::Cyan
        };

        auto lock = readLock();
        if (!m_root) return;

        std::vector<std::string> lines;
        std::vector<PagePtr> level{m_root};

        while (!level.empty()) {
            std::vector<PagePtr> below;
            std::string line, sep;

            for (PagePtr page : level) {
                line += sep + pageLabel(*page);
                sep = "  ";
                for (size_t i = 0; i < page->childCount(); ++i)
                    below.push_back(page->child(i));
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

    /**
     * @brief Guarda el arbol en binario conservando su forma exacta.
     * @param os stream abierto en modo binario.
     * @ingroup persistence
     * @complexity O(n)
     */
    void saveBinary(std::ostream& os) const {
        auto lock = readLock();
        os.write(binaryTag(), 4);
        WriteBinary(os, kBinaryVersion);
        WriteBinary(os, static_cast<std::uint64_t>(m_order));
        WriteBinary(os, static_cast<std::uint64_t>(m_size));
        WriteBinary(os, static_cast<std::uint32_t>(sizeof(value_type)));
        WriteBinary(os, static_cast<std::uint8_t>(m_root != nullptr));
        if (m_root) m_root->writeBinary(os);
        if (!os) throw std::runtime_error("saveBinary: error de escritura");
    }

    /**
     * @brief Reemplaza el contenido con un arbol guardado por saveBinary().
     *
     * El arbol adopta el orden guardado en el archivo. Si algo falla, el arbol
     * queda como estaba.
     *
     * @param is stream abierto en modo binario.
     * @throws std::runtime_error si la cabecera no corresponde a este tipo de
     *         arbol, el archivo esta truncado o el resultado no es valido.
     * @ingroup persistence
     * @complexity O(n)
     */
    void loadBinary(std::istream& is) {
        char tag[4];
        if (!is.read(tag, 4) || std::memcmp(tag, binaryTag(), 4) != 0)
            throw std::runtime_error(std::string("loadBinary: el archivo no es de tipo ") + binaryTag());

        std::uint32_t version = 0, valueSize = 0;
        std::uint64_t order = 0, count = 0;
        std::uint8_t  hasRoot = 0;
        ReadBinary(is, version);
        ReadBinary(is, order);
        ReadBinary(is, count);
        ReadBinary(is, valueSize);
        ReadBinary(is, hasRoot);
        if (version != kBinaryVersion)
            throw std::runtime_error("loadBinary: version de formato no soportada");
        if (valueSize != sizeof(value_type))
            throw std::runtime_error("loadBinary: el tipo de valor no coincide");

        PagePtr root = hasRoot ? Page::readBinary(is, order, nullptr) : nullptr;

        auto lock = writeLock();
        PagePtr oldRoot  = std::exchange(m_root, root);
        size_t  oldSize  = std::exchange(m_size, count);
        size_t  oldOrder = std::exchange(m_order, order);
        afterRebuild();

        if (!checkInvariants()) {
            delete std::exchange(m_root, oldRoot);
            m_size  = oldSize;
            m_order = oldOrder;
            afterRebuild();
            throw std::runtime_error("loadBinary: el arbol leido no cumple las invariantes");
        }
        delete oldRoot;
    }

private:
    template <typename Visit>
    static void visitPages(PagePtr page, size_t depth, PagePtr parent, Visit& visit) {
        if (!page) return;
        visit(static_cast<const Page&>(*page), depth, static_cast<const Page*>(parent));
        for (size_t i = 0; i < page->childCount(); ++i)
            visitPages(page->child(i), depth + 1, page, visit);
    }
};

#endif // __PAGEDTREE_H__
