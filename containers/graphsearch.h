#ifndef __GRAPHSEARCH_H__
#define __GRAPHSEARCH_H__

/**
 * @file graphsearch.h
 * @brief Busquedas en grafos (BFS, DFS y A*) que emiten eventos observables.
 * @ingroup graphs
 *
 * Los algoritmos son independientes de la visualizacion: reciben un
 * *observador*, cualquier invocable `void(const SearchEvent&)`, al que avisan
 * de cada paso. EventRecorder guarda los eventos para reproducirlos despues
 * (por ejemplo con AnimateSearch() de graphviewer.h).
 */

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../types.h"

/**
 * @brief Tipo de paso de una busqueda.
 * @ingroup graphs
 */
enum class SearchEventKind : std::uint8_t {
    Discover,  ///< Un vertice entra a la frontera (cola, pila o cola de prioridad).
    Visit,     ///< Un vertice se expande (sale de la frontera).
    Relax,     ///< A*: se encontro un camino mas corto hacia un vertice ya descubierto.
    Finish,    ///< DFS: se terminaron de explorar los vecinos de un vertice.
    Path       ///< El vertice (y la arista desde su padre) forma parte del camino final.
};

/// Nombre del tipo de evento en espanol. @ingroup graphs
inline std::string_view ToString(SearchEventKind kind) {
    switch (kind) {
        case SearchEventKind::Discover: return "descubrir";
        case SearchEventKind::Visit:    return "visitar";
        case SearchEventKind::Relax:    return "relajar";
        case SearchEventKind::Finish:   return "terminar";
        case SearchEventKind::Path:     return "camino";
    }
    return "?";
}

/**
 * @brief Un paso de la busqueda.
 * @ingroup graphs
 */
struct SearchEvent {
    SearchEventKind    kind;      ///< Tipo de paso.
    Ref                vertex;    ///< Vertice afectado.
    std::optional<Ref> from;      ///< Vertice desde el que se llego (arista from -> vertex).
    Real               cost = 0;  ///< Distancia en saltos (BFS/DFS) o costo acumulado g (A*).
};

/**
 * @brief Resultado de una busqueda.
 * @ingroup graphs
 */
struct SearchResult {
    bool                  found = false;  ///< true si se llego a la meta (o, sin meta, siempre).
    std::vector<Ref>      order;          ///< Vertices en el orden en que se expandieron.
    std::map<Ref, Ref>    parent;         ///< Padre de cada vertice alcanzado (arbol de busqueda).
    std::map<Ref, Real>   distance;       ///< Saltos (BFS), profundidad (DFS) o costo g (A*).
    std::vector<Ref>      path;           ///< Camino desde el origen hasta la meta (vacio si no hay).
    Real                  cost = 0;       ///< Costo del camino: saltos (BFS/DFS) o suma de pesos (A*).
    size_t                expanded = 0;   ///< Vertices expandidos.
};

/// Observador que no hace nada (por defecto). @ingroup graphs
struct NoObserver {
    /// Ignora el evento.
    void operator()(const SearchEvent&) const {}
};

/**
 * @brief Observador que guarda todos los eventos en orden.
 * @ingroup graphs
 *
 * Se pasa por referencia a los algoritmos: `BreadthFirstSearch(g, s, {}, recorder)`.
 */
class EventRecorder {
    std::vector<SearchEvent> m_events;

public:
    /// Guarda el evento.
    void operator()(const SearchEvent& event) { m_events.push_back(event); }
    /// Eventos guardados.
    const std::vector<SearchEvent>& events() const { return m_events; }
    /// Olvida los eventos guardados.
    void clear() { m_events.clear(); }
};

/**
 * @brief Heuristica nula: con ella A* se comporta como Dijkstra.
 * @ingroup graphs
 */
struct ZeroHeuristic {
    /// Siempre 0.
    template <typename Graph>
    Real operator()(const Graph&, Ref, Ref) const { return 0.0; }
};

/**
 * @brief Distancia euclidiana entre las posiciones de @p u y de la meta.
 * @ingroup graphs
 *
 * Si alguno de los dos vertices no tiene posicion devuelve 0. Es admisible
 * cuando cada peso es mayor o igual que la distancia entre sus extremos.
 */
struct EuclideanHeuristic {
    /// Distancia euclidiana (se llama con el lock de lector del grafo tomado).
    template <typename Graph>
    Real operator()(const Graph& graph, Ref u, Ref goal) const {
        const auto& a = graph.positionUnlocked(u);
        const auto& b = graph.positionUnlocked(goal);
        if (!a || !b) return 0.0;
        Real sum = 0.0;
        for (size_t d = 0; d < a->size(); ++d) sum += ((*a)[d] - (*b)[d]) * ((*a)[d] - (*b)[d]);
        return std::sqrt(sum);
    }
};

namespace graphsearch_detail {

/// Reconstruye el camino source -> goal desde @p parent y emite eventos Path.
template <typename Observer>
void BuildPath(SearchResult& result, Ref source, Ref goal, Observer& observer) {
    std::vector<Ref> reversed{goal};
    while (reversed.back() != source) reversed.push_back(result.parent.at(reversed.back()));
    result.path.assign(reversed.rbegin(), reversed.rend());

    std::optional<Ref> previous;
    for (Ref vertex : result.path) {
        observer(SearchEvent{SearchEventKind::Path, vertex, previous, result.distance.at(vertex)});
        previous = vertex;
    }
}

/// Lanza std::out_of_range si @p ref no esta en el grafo.
template <typename Graph>
void RequireVertex(const Graph& graph, Ref ref, std::string_view where) {
    if (!graph.containsUnlocked(ref))
        throw std::out_of_range(std::string(where) + ": el vertice " + std::to_string(ref) + " no existe");
}

} // namespace graphsearch_detail

/**
 * @brief Busqueda en anchura (BFS) desde @p source.
 * @ingroup graphs
 *
 * Explora por niveles con una cola. `distance` es el numero de aristas desde el
 * origen y el camino encontrado tiene el minimo numero de aristas (ignora los
 * pesos). Si hay @p goal, se detiene al expandirla.
 *
 * Eventos: Discover al encolar, Visit al desencolar y Path para el camino.
 *
 * @param graph    grafo (BaseGraph); se recorre con su lock de lector tomado.
 * @param source   vertice de origen.
 * @param goal     meta opcional.
 * @param observer invocable `void(const SearchEvent&)`.
 * @throws std::out_of_range si el origen o la meta no existen.
 * @complexity O(V + E)
 */
template <typename Graph, typename Observer = NoObserver>
SearchResult BreadthFirstSearch(const Graph& graph, Ref source, std::optional<Ref> goal = std::nullopt,
                                Observer&& observer = Observer{}) {
    return graph.withReadLock([&] {
        graphsearch_detail::RequireVertex(graph, source, "BreadthFirstSearch");
        if (goal) graphsearch_detail::RequireVertex(graph, *goal, "BreadthFirstSearch");

        SearchResult result;
        std::queue<Ref> pending;
        result.distance[source] = 0;
        pending.push(source);
        observer(SearchEvent{SearchEventKind::Discover, source, std::nullopt, 0});

        while (!pending.empty()) {
            const Ref u = pending.front();
            pending.pop();
            result.order.push_back(u);
            ++result.expanded;
            observer(SearchEvent{SearchEventKind::Visit, u, std::nullopt, result.distance[u]});
            if (goal && u == *goal) break;

            for (const auto& edge : graph.outEdgesUnlocked(u)) {
                if (result.distance.count(edge.to)) continue;
                result.distance[edge.to] = result.distance[u] + 1;
                result.parent[edge.to]   = u;
                pending.push(edge.to);
                observer(SearchEvent{SearchEventKind::Discover, edge.to, u, result.distance[edge.to]});
            }
        }

        result.found = !goal || result.distance.count(*goal);
        if (goal && result.found) {
            result.cost = result.distance[*goal];
            graphsearch_detail::BuildPath(result, source, *goal, observer);
        }
        return result;
    });
}

/**
 * @brief Busqueda en profundidad (DFS) desde @p source.
 * @ingroup graphs
 *
 * Iterativa con una pila explicita de (vertice, siguiente arista), asi que
 * visita en el mismo orden que la version recursiva sin riesgo de desbordar
 * la pila del programa. `distance` es la profundidad en el arbol DFS. Si hay
 * @p goal, se detiene al descubrirla; el camino es el del arbol DFS (no
 * necesariamente el mas corto).
 *
 * Eventos: Discover y Visit al entrar a un vertice, Finish al salir y Path.
 *
 * @throws std::out_of_range si el origen o la meta no existen.
 * @complexity O(V + E)
 */
template <typename Graph, typename Observer = NoObserver>
SearchResult DepthFirstSearch(const Graph& graph, Ref source, std::optional<Ref> goal = std::nullopt,
                              Observer&& observer = Observer{}) {
    return graph.withReadLock([&] {
        graphsearch_detail::RequireVertex(graph, source, "DepthFirstSearch");
        if (goal) graphsearch_detail::RequireVertex(graph, *goal, "DepthFirstSearch");

        SearchResult result;
        std::vector<std::pair<Ref, size_t>> stack;

        auto enter = [&](Ref v, std::optional<Ref> from) {
            result.distance[v] = from ? result.distance[*from] + 1 : 0;
            if (from) result.parent[v] = *from;
            observer(SearchEvent{SearchEventKind::Discover, v, from, result.distance[v]});
            observer(SearchEvent{SearchEventKind::Visit, v, from, result.distance[v]});
            result.order.push_back(v);
            ++result.expanded;
            stack.push_back({v, 0});
        };

        enter(source, std::nullopt);
        bool reached = goal && source == *goal;
        while (!stack.empty() && !reached) {
            const Ref u = stack.back().first;
            const auto& edges = graph.outEdgesUnlocked(u);
            const size_t next = stack.back().second++;
            if (next < edges.size()) {
                const Ref v = edges[next].to;
                if (result.distance.count(v)) continue;
                enter(v, u);
                reached = goal && v == *goal;
            } else {
                observer(SearchEvent{SearchEventKind::Finish, u, std::nullopt, result.distance[u]});
                stack.pop_back();
            }
        }

        result.found = !goal || reached;
        if (goal && result.found) {
            result.cost = result.distance[*goal];
            graphsearch_detail::BuildPath(result, source, *goal, observer);
        }
        return result;
    });
}

/**
 * @brief A*: camino de costo minimo de @p source a @p goal guiado por una heuristica.
 * @ingroup graphs
 *
 * Expande el vertice con menor `f = g + h`, donde @c g es el costo acumulado
 * desde el origen y @c h la estimacion hasta la meta. Con una heuristica
 * **admisible** (que nunca sobreestima) el camino es optimo; si ademas es
 * consistente, cada vertice se expande una sola vez. Si se encuentra un camino
 * mejor hacia un vertice ya cerrado, se reabre, asi que el resultado sigue
 * siendo optimo con heuristicas solo admisibles.
 *
 * - La cola de prioridad usa borrado perezoso: las entradas viejas se descartan
 *   al salir. Los empates se resuelven por orden de llegada (determinista).
 * - Con ZeroHeuristic, A* es el algoritmo de Dijkstra.
 *
 * Eventos: Discover la primera vez que se alcanza un vertice, Relax cuando se
 * mejora su costo, Visit al expandirlo y Path para el camino.
 *
 * @param graph     grafo (BaseGraph); se recorre con su lock de lector tomado.
 * @param source    vertice de origen.
 * @param goal      vertice meta.
 * @param heuristic invocable `Real(const Graph&, Ref u, Ref goal)`; por defecto EuclideanHeuristic.
 * @param observer  invocable `void(const SearchEvent&)`.
 * @throws std::out_of_range si el origen o la meta no existen.
 * @throws std::domain_error si el grafo tiene algun peso negativo.
 * @complexity O(E log V) con una heuristica consistente.
 */
template <typename Graph, typename Heuristic = EuclideanHeuristic, typename Observer = NoObserver>
SearchResult AStarSearch(const Graph& graph, Ref source, Ref goal, Heuristic heuristic = Heuristic{},
                         Observer&& observer = Observer{}) {
    return graph.withReadLock([&] {
        graphsearch_detail::RequireVertex(graph, source, "AStarSearch");
        graphsearch_detail::RequireVertex(graph, goal, "AStarSearch");
        graph.forEachEdgeUnlocked([](Ref, Ref, auto weight) {
            if (weight < 0) throw std::domain_error("AStarSearch: el grafo tiene pesos negativos");
        });

        SearchResult result;
        // (f, orden de llegada, g, vertice): menor f primero y, si empatan, el mas antiguo
        using Entry = std::tuple<Real, std::uint64_t, Real, Ref>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        std::set<Ref> closed;
        std::uint64_t arrival = 0;

        result.distance[source] = 0;
        open.push({heuristic(graph, source, goal), arrival++, 0.0, source});
        observer(SearchEvent{SearchEventKind::Discover, source, std::nullopt, 0});

        while (!open.empty()) {
            const auto [f, order, g, u] = open.top();
            open.pop();
            (void)f;
            (void)order;
            if (g > result.distance[u] || closed.count(u)) continue;  // entrada vieja

            closed.insert(u);
            result.order.push_back(u);
            ++result.expanded;
            observer(SearchEvent{SearchEventKind::Visit, u, std::nullopt, g});
            if (u == goal) {
                result.found = true;
                break;
            }

            for (const auto& edge : graph.outEdgesUnlocked(u)) {
                const Real tentative = g + Real(edge.weight);
                auto known = result.distance.find(edge.to);
                const bool first = known == result.distance.end();
                if (!first && tentative >= known->second) continue;

                result.distance[edge.to] = tentative;
                result.parent[edge.to]   = u;
                closed.erase(edge.to);  // se reabre si ya estaba cerrado
                open.push({tentative + heuristic(graph, edge.to, goal), arrival++, tentative, edge.to});
                observer(SearchEvent{first ? SearchEventKind::Discover : SearchEventKind::Relax,
                                     edge.to, u, tentative});
            }
        }

        if (result.found) {
            result.cost = result.distance[goal];
            graphsearch_detail::BuildPath(result, source, goal, observer);
        }
        return result;
    });
}

#endif // __GRAPHSEARCH_H__
