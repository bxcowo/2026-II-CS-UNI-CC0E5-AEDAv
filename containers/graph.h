#ifndef __GRAPH_H__
#define __GRAPH_H__

/**
 * @file graph.h
 * @brief Grafo general ponderado (dirigido o no dirigido) con persistencia y concurrencia.
 * @ingroup graphs
 */

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "GeneralNode.h"
#include "GeneralIterator.h"
#include "GeneralContainer.h"
#include "mixins.h"
#include "../utilities/binaryio.h"
#include "../utilities/rwlock.h"

/**
 * @defgroup graphs Grafos
 * @brief Grafo general, algoritmos de busqueda (BFS, DFS, A*) y su visualizacion.
 */

/**
 * @brief Arista saliente: vertice destino y peso.
 * @ingroup graphs
 * @tparam W tipo del peso.
 */
template <typename W>
struct GraphEdge {
    Ref to;      ///< Vertice destino.
    W   weight;  ///< Peso de la arista.

    /// Igualdad de destino y peso.
    bool operator==(const GraphEdge&) const = default;
};

/**
 * @brief Registro interno de un vertice: su nodo, su posicion opcional y sus aristas salientes.
 * @ingroup graphs
 */
template <typename V, typename W, size_t Dim>
struct GraphVertex {
    using Node  = GeneralNode<V>;            ///< Valor y Ref del vertice.
    using Point = std::array<Real, Dim>;     ///< Posicion en Dim dimensiones.

    Node                       node;  ///< Valor del vertice; su Ref es el id.
    std::optional<Point>       pos;   ///< Posicion (para A* y para dibujar).
    std::vector<GraphEdge<W>>  out;   ///< Aristas salientes en orden de insercion.
};

/**
 * @brief Recorre los vertices de un grafo en orden de Ref.
 * @ingroup graphs
 * @tparam Map  mapa Ref -> GraphVertex.
 * @tparam Node tipo de nodo (GeneralNode<V>).
 */
template <typename Map, typename Node>
class GraphVertexIterator : public GeneralIterator<GraphVertexIterator<Map, Node>, Node> {
public:
    using MySelf = GraphVertexIterator<Map, Node>;   ///< Este tipo.
    using Parent = GeneralIterator<MySelf, Node>;    ///< Base CRTP.
    using MapIt  = typename Map::const_iterator;     ///< Iterador del mapa.

private:
    MapIt m_it{}, m_end{};

    static Node* pointer(MapIt it, MapIt end) {
        return it == end ? nullptr : const_cast<Node*>(&it->second.node);
    }

public:
    /// Iterador de fin.
    GraphVertexIterator(std::nullptr_t = nullptr) : Parent(nullptr) {}
    /// Iterador en @p it (el mapa termina en @p end).
    GraphVertexIterator(MapIt it, MapIt end) : Parent(pointer(it, end)), m_it(it), m_end(end) {}

    /// Siguiente vertice en orden de Ref.
    MySelf& operator++() {
        if (m_it != m_end) ++m_it;
        this->m_ptr = pointer(m_it, m_end);
        return *this;
    }
};

/**
 * @brief Tipos del grafo.
 * @ingroup graphs
 *
 * @tparam V        valor de cada vertice.
 * @tparam W        peso de las aristas (aritmetico).
 * @tparam Directed true para un grafo dirigido.
 * @tparam Dim      dimension de las posiciones opcionales de los vertices.
 */
template <typename V, typename W = Real, bool Directed = false, size_t Dim = 2>
struct GraphTraits {
    static_assert(std::is_arithmetic_v<W>, "GraphTraits: el peso debe ser numerico");

    using value_type      = V;                                   ///< Valor de los vertices.
    using Compare         = std::less<V>;                        ///< Orden de valores (no se usa en la estructura).
    using Node            = GeneralNode<V>;                      ///< Vertice (valor, Ref).
    using Weight          = W;                                   ///< Peso.
    using Edge            = GraphEdge<W>;                        ///< Arista saliente.
    using Vertex          = GraphVertex<V, W, Dim>;              ///< Registro de vertice.
    using Point           = typename Vertex::Point;              ///< Posicion.
    using VertexMap       = std::map<Ref, Vertex>;               ///< Vertices ordenados por Ref.
    using ForwardIterator = GraphVertexIterator<VertexMap, Node>;///< Recorrido de vertices.
    static constexpr bool   directed  = Directed;                ///< true si es dirigido.
    static constexpr size_t dimension = Dim;                     ///< Dimension de las posiciones.
};

namespace graph_detail {

/// Escribe un valor en texto; los strings van entre comillas para admitir espacios y comas.
template <typename T>
void WriteText(std::ostream& os, const T& value) {
    if constexpr (std::is_same_v<T, std::string>) os << std::quoted(value);
    else os << value;
}

/// Lee un valor escrito con WriteText().
template <typename T>
void ReadText(std::istream& is, T& value) {
    if constexpr (std::is_same_v<T, std::string>) is >> std::quoted(value);
    else is >> value;
}

} // namespace graph_detail

template <typename Traits, template <typename> typename... Mixins>
class BaseGraph;

/// Grafo con los mixins de recorrido del repositorio. @ingroup graphs
template <typename Traits>
using Graph = BaseGraph<Traits, Callable, Applicable, Searchable, Printable, Readable>;

/// Grafo no dirigido. @ingroup graphs
template <typename V, typename W = Real, size_t Dim = 2>
using UndirectedGraph = Graph<GraphTraits<V, W, false, Dim>>;

/// Grafo dirigido. @ingroup graphs
template <typename V, typename W = Real, size_t Dim = 2>
using DirectedGraph = Graph<GraphTraits<V, W, true, Dim>>;

/**
 * @brief Grafo general ponderado con listas de adyacencia.
 * @ingroup graphs
 *
 * - Cada vertice es un GeneralNode<V>: su **Ref es el identificador** del
 *   vertice (unico) y su valor es el dato asociado. Opcionalmente tiene una
 *   posicion en @c Dim dimensiones, que usan la heuristica de A* y el visor.
 * - Las aristas tienen peso. En un grafo no dirigido cada arista se guarda en
 *   ambos sentidos, pero edgeCount() la cuenta una vez. No hay aristas
 *   paralelas: agregar una arista existente actualiza su peso. Se admiten lazos.
 * - Los vertices se recorren en orden de Ref y las aristas salientes en orden
 *   de insercion, asi que BFS y DFS son deterministas.
 *
 * ### Concurrencia
 * Igual que los arboles paginados: los lectores toman solo un lock compartido
 * (WriterPreferringRWLock) y pueden trabajar en paralelo; los escritores toman
 * primero @c m_mutex (el recursivo de ContainerCore, que usan los mixins) y luego
 * el lock exclusivo. Los algoritmos de graphsearch.h corren completos dentro de
 * withReadLock(), asi que ven un estado consistente del grafo.
 *
 * ### Persistencia
 * - Texto (save(), load(), operator<< y operator>>), una linea por elemento:
 *   @code
 *   graph <dirigido 0|1> <dim> <vertices> <aristas>
 *   v <ref> <valor> <tienePos 0|1> [x y ...]
 *   e <u> <v> <peso>
 *   end
 *   @endcode
 * - Binario (saveBinary(), loadBinary()): conserva tambien el orden de las
 *   listas de adyacencia.
 *
 * @tparam Traits GraphTraits<V, W, Directed, Dim>.
 * @tparam Mixins mixins de GeneralContainer.
 *
 * @invariant isValid(): las aristas apuntan a vertices existentes, no hay
 *            destinos repetidos, en no dirigidos cada arista tiene su reversa
 *            con el mismo peso y edgeCount() coincide.
 */
template <typename Traits, template <typename> typename... Mixins>
class BaseGraph : public GeneralContainer<Traits, Mixins...> {
public:
    using Parent    = GeneralContainer<Traits, Mixins...>;  ///< Contenedor general.
    using typename Parent::value_type;
    using typename Parent::Node;
    using typename Parent::ForwardIterator;
    using Weight    = typename Traits::Weight;              ///< Peso.
    using Edge      = typename Traits::Edge;                ///< Arista saliente.
    using Vertex    = typename Traits::Vertex;              ///< Registro de vertice.
    using Point     = typename Traits::Point;               ///< Posicion.
    using VertexMap = typename Traits::VertexMap;           ///< Mapa de vertices.
    using ReadLock  = std::shared_lock<WriterPreferringRWLock>;  ///< Lock de lector.

    static constexpr bool   directed  = Traits::directed;   ///< true si es dirigido.
    static constexpr size_t dimension = Traits::dimension;  ///< Dimension de las posiciones.
    static constexpr std::uint32_t kBinaryVersion = 1;      ///< Version del formato binario.

    /// Lock de escritor: primero el mutex recursivo y luego el exclusivo.
    struct WriteLock {
        std::unique_lock<std::recursive_mutex>   core;  ///< m_mutex de ContainerCore.
        std::unique_lock<WriterPreferringRWLock> rw;    ///< m_rw en modo exclusivo.
    };

protected:
    using Parent::m_mutex;
    VertexMap m_vertices;                 ///< Vertices por Ref.
    size_t    m_edges = 0;                ///< Aristas (en no dirigidos, una por par).
    mutable WriterPreferringRWLock m_rw;  ///< Lectores/escritor.

    /// Toma el lock de lector.
    ReadLock  readLock()  const { return ReadLock(m_rw); }
    /// Toma el lock de escritor (m_mutex y luego m_rw).
    WriteLock writeLock() const { return WriteLock{std::unique_lock(m_mutex), std::unique_lock(m_rw)}; }

    /// Vertice @p ref o excepcion; requiere algun lock.
    static Vertex& at(VertexMap& vertices, Ref ref, std::string_view where) {
        auto it = vertices.find(ref);
        if (it == vertices.end())
            throw std::out_of_range(std::string(where) + ": el vertice " + std::to_string(ref) + " no existe");
        return it->second;
    }

    /// Busca la arista u -> v en la lista de @p from.
    static typename std::vector<Edge>::iterator findEdge(Vertex& from, Ref to) {
        auto it = from.out.begin();
        while (it != from.out.end() && it->to != to) ++it;
        return it;
    }

    /**
     * @brief Agrega o actualiza la arista u -> v (y v -> u si no es dirigido).
     * @return true si la arista es nueva.
     */
    static bool linkUnlocked(VertexMap& vertices, size_t& edges, Ref u, Ref v, Weight w) {
        Vertex& from = at(vertices, u, "Graph::addEdge");
        Vertex& to   = at(vertices, v, "Graph::addEdge");
        auto existing = findEdge(from, v);
        const bool added = existing == from.out.end();
        if (added) from.out.push_back({v, w});
        else existing->weight = w;

        if (!directed && u != v) {
            auto back = findEdge(to, u);
            if (back == to.out.end()) to.out.push_back({u, w});
            else back->weight = w;
        }
        if (added) ++edges;
        return added;
    }

    /// Verifica las invariantes de @p vertices con @p edges aristas.
    static bool checkUnlocked(const VertexMap& vertices, size_t edges) {
        size_t entries = 0, loops = 0;
        for (const auto& [ref, vertex] : vertices) {
            if (vertex.node.getRef() != ref) return false;
            for (size_t i = 0; i < vertex.out.size(); ++i) {
                const Edge& e = vertex.out[i];
                auto target = vertices.find(e.to);
                if (target == vertices.end()) return false;
                for (size_t j = 0; j < i; ++j)
                    if (vertex.out[j].to == e.to) return false;  // arista paralela
                if (e.to == ref) ++loops;
                if (!directed && e.to != ref) {
                    bool symmetric = false;
                    for (const Edge& back : target->second.out)
                        symmetric = symmetric || (back.to == ref && back.weight == e.weight);
                    if (!symmetric) return false;
                }
                ++entries;
            }
        }
        return (directed ? entries : (entries - loops) / 2 + loops) == edges;
    }

public:
    /// Grafo vacio.
    BaseGraph() : ContainerCore<Traits>(), Parent() {}

    /// Copia profunda.
    BaseGraph(const BaseGraph& another) : ContainerCore<Traits>(), Parent() { *this = another; }

    /// Toma los vertices de @p another, que queda vacio.
    BaseGraph(BaseGraph&& another) noexcept : ContainerCore<Traits>(), Parent() { *this = std::move(another); }

    /// Agrega cada par (valor, Ref) como vertice.
    BaseGraph(std::initializer_list<std::pair<value_type, Ref>> values) : ContainerCore<Traits>(), Parent() {
        for (const auto& [value, ref] : values) addVertex(value, ref);
    }

    /// Copia profunda.
    BaseGraph& operator=(const BaseGraph& another) {
        if (this == &another) return *this;
        std::scoped_lock core(m_mutex, another.m_mutex);
        std::unique_lock mine(m_rw);
        ReadLock         theirs(another.m_rw);
        m_vertices = another.m_vertices;
        m_edges    = another.m_edges;
        return *this;
    }

    /// Movimiento.
    BaseGraph& operator=(BaseGraph&& another) noexcept {
        if (this == &another) return *this;
        std::scoped_lock core(m_mutex, another.m_mutex);
        std::scoped_lock rw(m_rw, another.m_rw);
        m_vertices = std::move(another.m_vertices);
        m_edges    = std::exchange(another.m_edges, 0);
        another.m_vertices.clear();
        return *this;
    }

    ~BaseGraph() override = default;

    /// true si el grafo es dirigido.
    static constexpr bool isDirected() { return directed; }

    // ------------------------------------------------------------------ escritura

    /**
     * @brief Agrega un vertice con id @p ref, valor @p value y posicion opcional.
     * @throws std::invalid_argument si ya existe un vertice con ese Ref.
     * @complexity O(log V)
     */
    void addVertex(const value_type& value, Ref ref, std::optional<Point> pos = std::nullopt) {
        auto lock = writeLock();
        if (m_vertices.count(ref))
            throw std::invalid_argument("Graph::addVertex: el vertice " + std::to_string(ref) + " ya existe");
        m_vertices.emplace(ref, Vertex{Node(value, ref), pos, {}});
    }

    /// Agrega un vertice sin posicion; requerido por ContainerCore.
    void push_back(const value_type& value, Ref ref) override { addVertex(value, ref); }

    /**
     * @brief Elimina el vertice @p ref y todas sus aristas incidentes.
     * @throws std::out_of_range si no existe.
     * @complexity O(grado) en no dirigidos; O(V + E) en dirigidos (aristas entrantes).
     */
    void removeVertex(Ref ref) {
        auto lock = writeLock();
        Vertex& vertex = at(m_vertices, ref, "Graph::removeVertex");
        m_edges -= vertex.out.size();

        if constexpr (directed) {
            for (auto& [other, record] : m_vertices) {
                if (other == ref) continue;
                auto incoming = findEdge(record, ref);
                if (incoming != record.out.end()) {
                    record.out.erase(incoming);
                    --m_edges;
                }
            }
        } else {
            for (const Edge& e : vertex.out) {
                if (e.to == ref) continue;
                Vertex& neighbor = m_vertices.at(e.to);
                neighbor.out.erase(findEdge(neighbor, ref));
            }
        }
        m_vertices.erase(ref);
    }

    /**
     * @brief Agrega la arista u -> v con peso @p w (ambos sentidos si no es dirigido).
     *
     * Si la arista ya existe, solo actualiza su peso.
     * @return true si la arista es nueva.
     * @throws std::out_of_range si falta algun vertice.
     * @complexity O(log V + grado)
     */
    bool addEdge(Ref u, Ref v, Weight w = Weight(1)) {
        auto lock = writeLock();
        return linkUnlocked(m_vertices, m_edges, u, v, w);
    }

    /**
     * @brief Elimina la arista u -> v (y su reversa si no es dirigido).
     * @return false si la arista no existia.
     * @throws std::out_of_range si falta algun vertice.
     */
    bool removeEdge(Ref u, Ref v) {
        auto lock = writeLock();
        Vertex& from = at(m_vertices, u, "Graph::removeEdge");
        Vertex& to   = at(m_vertices, v, "Graph::removeEdge");
        auto edge = findEdge(from, v);
        if (edge == from.out.end()) return false;
        from.out.erase(edge);
        if (!directed && u != v) to.out.erase(findEdge(to, u));
        --m_edges;
        return true;
    }

    /// Cambia (o quita, con nullopt) la posicion de @p ref.
    void setPosition(Ref ref, std::optional<Point> pos) {
        auto lock = writeLock();
        at(m_vertices, ref, "Graph::setPosition").pos = pos;
    }

    /// Elimina todos los vertices y aristas.
    void clear() override {
        auto lock = writeLock();
        m_vertices.clear();
        m_edges = 0;
    }

    // ------------------------------------------------------------------ lectura

    /// Numero de vertices.
    size_t vertexCount() const { auto lock = readLock(); return m_vertices.size(); }
    /// Numero de aristas (en no dirigidos, una por par de vertices).
    size_t edgeCount()   const { auto lock = readLock(); return m_edges; }
    /// Numero de vertices (como en los demas contenedores).
    size_t size()        const { return vertexCount(); }
    /// true si no hay vertices.
    bool   empty()       const override { auto lock = readLock(); return m_vertices.empty(); }

    /// true si existe el vertice @p ref.
    bool contains(Ref ref) const { auto lock = readLock(); return m_vertices.count(ref) > 0; }

    /// Vertice @p ref (valor y Ref), o nullopt.
    std::optional<Node> vertex(Ref ref) const {
        auto lock = readLock();
        auto it = m_vertices.find(ref);
        if (it == m_vertices.end()) return std::nullopt;
        return it->second.node;
    }

    /// Posicion de @p ref (nullopt si no tiene).
    /// @throws std::out_of_range si el vertice no existe.
    std::optional<Point> position(Ref ref) const {
        auto lock = readLock();
        return positionUnlocked(ref);
    }

    /// true si existe la arista u -> v.
    bool hasEdge(Ref u, Ref v) const { return weight(u, v).has_value(); }

    /// Peso de la arista u -> v, o nullopt si no existe.
    std::optional<Weight> weight(Ref u, Ref v) const {
        auto lock = readLock();
        auto it = m_vertices.find(u);
        if (it == m_vertices.end()) return std::nullopt;
        for (const Edge& e : it->second.out)
            if (e.to == v) return e.weight;
        return std::nullopt;
    }

    /// Copia de las aristas salientes de @p ref.
    /// @throws std::out_of_range si el vertice no existe.
    std::vector<Edge> neighbors(Ref ref) const {
        auto lock = readLock();
        return outEdgesUnlocked(ref);
    }

    /// Verifica las invariantes del grafo.
    bool isValid() const {
        auto lock = readLock();
        return checkUnlocked(m_vertices, m_edges);
    }

    /// Primer vertice (en orden de Ref).
    ForwardIterator begin() const override {
        auto lock = readLock();
        return ForwardIterator(m_vertices.begin(), m_vertices.end());
    }

    /// Fin del recorrido de vertices.
    ForwardIterator end() const override { return ForwardIterator(nullptr); }

    // --------------------------------------------- acceso bajo un lock de lector

    /**
     * @brief Ejecuta @p fn con el lock de lector tomado y devuelve su resultado.
     *
     * Dentro de @p fn se usan los metodos *Unlocked(). @p fn no debe modificar el
     * grafo ni pedir otro lock de lector (ver WriterPreferringRWLock).
     */
    template <typename Fn>
    decltype(auto) withReadLock(Fn&& fn) const {
        auto lock = readLock();
        return std::forward<Fn>(fn)();
    }

    /// true si existe @p ref. Requiere withReadLock().
    bool containsUnlocked(Ref ref) const { return m_vertices.count(ref) > 0; }

    /// Aristas salientes de @p ref. Requiere withReadLock().
    /// @throws std::out_of_range si el vertice no existe.
    const std::vector<Edge>& outEdgesUnlocked(Ref ref) const {
        return at(const_cast<VertexMap&>(m_vertices), ref, "Graph::outEdges").out;
    }

    /// Posicion de @p ref. Requiere withReadLock().
    /// @throws std::out_of_range si el vertice no existe.
    const std::optional<Point>& positionUnlocked(Ref ref) const {
        return at(const_cast<VertexMap&>(m_vertices), ref, "Graph::position").pos;
    }

    /// Nodo (valor, Ref) de @p ref. Requiere withReadLock().
    const Node& vertexUnlocked(Ref ref) const {
        return at(const_cast<VertexMap&>(m_vertices), ref, "Graph::vertex").node;
    }

    /// Visita cada vertice: `fn(const Node&, const std::optional<Point>&)`. Requiere withReadLock().
    template <typename Fn>
    void forEachVertexUnlocked(Fn&& fn) const {
        for (const auto& [ref, vertex] : m_vertices) fn(vertex.node, vertex.pos);
    }

    /**
     * @brief Visita cada arista una vez: `fn(Ref u, Ref v, Weight w)`. Requiere withReadLock().
     *
     * En un grafo no dirigido, cada par se visita una sola vez (con u <= v).
     */
    template <typename Fn>
    void forEachEdgeUnlocked(Fn&& fn) const {
        for (const auto& [ref, vertex] : m_vertices)
            for (const Edge& e : vertex.out)
                if (directed || ref <= e.to) fn(ref, e.to, e.weight);
    }

    /// Como forEachVertexUnlocked() pero tomando el lock de lector.
    template <typename Fn>
    void forEachVertex(Fn&& fn) const { auto lock = readLock(); forEachVertexUnlocked(std::forward<Fn>(fn)); }

    /// Como forEachEdgeUnlocked() pero tomando el lock de lector.
    template <typename Fn>
    void forEachEdge(Fn&& fn) const { auto lock = readLock(); forEachEdgeUnlocked(std::forward<Fn>(fn)); }

    // ------------------------------------------------------------- persistencia

    /**
     * @brief Escribe el grafo en el formato de texto por lineas.
     * @ingroup persistence
     * @complexity O(V + E)
     */
    void save(std::ostream& os) const {
        auto lock = readLock();
        // El formato no debe depender del estado del stream (boolalpha, precision, ...)
        const std::ios_base::fmtflags flags = os.flags();
        const std::streamsize precision = os.precision();
        os.flags(std::ios_base::dec);
        os.precision(std::numeric_limits<Real>::max_digits10);

        os << "graph " << size_t(directed) << ' ' << dimension << ' ' << m_vertices.size() << ' ' << m_edges << '\n';
        for (const auto& [ref, vertex] : m_vertices) {
            os << "v " << ref << ' ';
            graph_detail::WriteText(os, vertex.node.getValue());
            os << ' ' << size_t(vertex.pos.has_value());
            if (vertex.pos)
                for (Real c : *vertex.pos) os << ' ' << c;
            os << '\n';
        }
        forEachEdgeUnlocked([&](Ref u, Ref v, Weight w) { os << "e " << u << ' ' << v << ' ' << w << '\n'; });
        os << "end\n";

        os.flags(flags);
        os.precision(precision);
    }

    /**
     * @brief Reemplaza el contenido con un grafo escrito por save().
     *
     * Si algo falla, el grafo queda como estaba.
     * @throws std::runtime_error si el formato no es valido o no coincide
     *         el tipo (dirigido / dimension).
     * @ingroup persistence
     */
    void load(std::istream& is) {
        std::string word;
        size_t fileDirected = 0;
        size_t dim = 0, vertexTotal = 0, edgeTotal = 0;
        if (!(is >> word >> fileDirected >> dim >> vertexTotal >> edgeTotal) || word != "graph")
            throw std::runtime_error("Graph::load: cabecera invalida");
        if (bool(fileDirected) != directed || dim != dimension)
            throw std::runtime_error("Graph::load: el archivo es de otro tipo de grafo");

        VertexMap vertices;
        size_t edges = 0;
        try {
            while (is >> word && word != "end") {
                if (word == "v") {
                    Ref ref{};
                    value_type value{};
                    size_t hasPos = 0;
                    is >> ref;
                    graph_detail::ReadText(is, value);
                    is >> hasPos;
                    std::optional<Point> pos;
                    if (hasPos) {
                        Point p{};
                        for (Real& c : p) is >> c;
                        pos = p;
                    }
                    if (!is || !vertices.emplace(ref, Vertex{Node(value, ref), pos, {}}).second)
                        throw std::runtime_error("Graph::load: vertice invalido o repetido");
                } else if (word == "e") {
                    Ref u{}, v{};
                    Weight w{};
                    if (!(is >> u >> v >> w)) throw std::runtime_error("Graph::load: arista invalida");
                    linkUnlocked(vertices, edges, u, v, w);
                } else {
                    throw std::runtime_error("Graph::load: linea desconocida '" + word + "'");
                }
            }
        } catch (const std::out_of_range& e) {
            throw std::runtime_error(std::string("Graph::load: ") + e.what());
        }
        if (word != "end" || vertices.size() != vertexTotal || edges != edgeTotal)
            throw std::runtime_error("Graph::load: archivo incompleto");

        auto lock = writeLock();
        m_vertices = std::move(vertices);
        m_edges    = edges;
    }

    /// Escribe el grafo con save().
    friend std::ostream& operator<<(std::ostream& os, const BaseGraph& graph) {
        graph.save(os);
        return os;
    }

    /// Lee el grafo con load(); si falla, marca el stream con failbit.
    friend std::istream& operator>>(std::istream& is, BaseGraph& graph) {
        try {
            graph.load(is);
        } catch (const std::runtime_error&) {
            is.setstate(std::ios::failbit);
        }
        return is;
    }

    /**
     * @brief Guarda el grafo en binario, incluido el orden de las listas de adyacencia.
     * @ingroup persistence
     * @complexity O(V + E)
     */
    void saveBinary(std::ostream& os) const {
        auto lock = readLock();
        os.write("GRF1", 4);
        WriteBinary(os, kBinaryVersion);
        WriteBinary(os, static_cast<std::uint8_t>(directed));
        WriteBinary(os, static_cast<std::uint32_t>(dimension));
        WriteBinary(os, static_cast<std::uint32_t>(sizeof(value_type)));
        WriteBinary(os, static_cast<std::uint32_t>(sizeof(Weight)));
        WriteBinary(os, static_cast<std::uint64_t>(m_vertices.size()));
        WriteBinary(os, static_cast<std::uint64_t>(m_edges));
        for (const auto& [ref, vertex] : m_vertices) {
            WriteBinary(os, vertex.node);
            WriteBinary(os, static_cast<std::uint8_t>(vertex.pos.has_value()));
            if (vertex.pos) WriteBinary(os, *vertex.pos);
            WriteBinary(os, static_cast<std::uint64_t>(vertex.out.size()));
            for (const Edge& e : vertex.out) {
                WriteBinary(os, e.to);
                WriteBinary(os, e.weight);
            }
        }
        if (!os) throw std::runtime_error("Graph::saveBinary: error de escritura");
    }

    /**
     * @brief Reemplaza el contenido con un grafo guardado por saveBinary().
     *
     * Si algo falla, el grafo queda como estaba.
     * @throws std::runtime_error si la cabecera no corresponde, el archivo esta
     *         truncado o el grafo leido no cumple las invariantes.
     * @ingroup persistence
     */
    void loadBinary(std::istream& is) {
        std::string tag(4, '\0');
        if (!is.read(tag.data(), 4) || tag != "GRF1")
            throw std::runtime_error("Graph::loadBinary: el archivo no es de tipo GRF1");

        std::uint32_t version = 0, dim = 0, valueSize = 0, weightSize = 0;
        std::uint8_t  fileDirected = 0;
        std::uint64_t vertexTotal = 0, edgeTotal = 0;
        ReadBinary(is, version);
        ReadBinary(is, fileDirected);
        ReadBinary(is, dim);
        ReadBinary(is, valueSize);
        ReadBinary(is, weightSize);
        ReadBinary(is, vertexTotal);
        ReadBinary(is, edgeTotal);
        if (version != kBinaryVersion || bool(fileDirected) != directed || dim != dimension
            || valueSize != sizeof(value_type) || weightSize != sizeof(Weight))
            throw std::runtime_error("Graph::loadBinary: el archivo es de otro tipo de grafo");

        VertexMap vertices;
        for (std::uint64_t i = 0; i < vertexTotal; ++i) {
            Vertex vertex;
            std::uint8_t hasPos = 0;
            std::uint64_t degree = 0;
            ReadBinary(is, vertex.node);
            ReadBinary(is, hasPos);
            if (hasPos) {
                Point p{};
                ReadBinary(is, p);
                vertex.pos = p;
            }
            ReadBinary(is, degree);
            vertex.out.resize(degree);
            for (Edge& e : vertex.out) {
                ReadBinary(is, e.to);
                ReadBinary(is, e.weight);
            }
            const Ref ref = vertex.node.getRef();
            if (!vertices.emplace(ref, std::move(vertex)).second)
                throw std::runtime_error("Graph::loadBinary: vertice repetido");
        }
        if (!checkUnlocked(vertices, edgeTotal))
            throw std::runtime_error("Graph::loadBinary: el grafo leido no cumple las invariantes");

        auto lock = writeLock();
        m_vertices = std::move(vertices);
        m_edges    = edgeTotal;
    }
};

#endif // __GRAPH_H__
