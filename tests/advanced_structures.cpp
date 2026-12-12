#include <cassert>
#include <sstream>
#include <vector>

#include "../containers/bplustree.h"
#include "../containers/rtree.h"
#include "../containers/graph.h"
#include "../containers/graphsearch.h"

namespace {

void TestBPlusTree() {
    BPlusTree<BPlusTreeAscTraits<int>> tree(4);
    for (Ref ref = 1; ref <= 40; ++ref)
        tree.insert(static_cast<int>(ref / 2), ref);

    assert(tree.size() == 40);
    assert(tree.isValid());
    assert(tree.find(10).has_value());

    std::vector<int> range;
    const size_t count = tree.range(8, 10, [&](const auto& node) {
        range.push_back(node.getValue());
    });
    assert(count == range.size());
    assert(count == 6);
    assert((range == std::vector<int>{8, 8, 9, 9, 10, 10}));

    tree.remove(10, 21);
    assert(tree.size() == 39);
    assert(tree.isValid());

    std::stringstream binary(std::ios::in | std::ios::out | std::ios::binary);
    tree.saveBinary(binary);
    binary.seekg(0);
    BPlusTree<BPlusTreeAscTraits<int>> loaded;
    loaded.loadBinary(binary);
    assert(loaded.size() == tree.size());
    assert(loaded.isValid());
}

void TestRTree() {
    using Box = Rect<double, 2>;
    QuadraticRTree<double, 2> tree(4);
    tree.insert(Box::box({0, 0}, {2, 2}), 1);
    tree.insert(Box::box({3, 3}, {5, 5}), 2);
    tree.insert(Box::point({2, 2}), 3);

    assert(tree.size() == 3);
    assert(tree.isValid());
    assert(tree.query(Box::box({1, 1}, {3, 3})).size() == 3);
    assert(tree.query(Box::box({10, 10}, {11, 11})).empty());

    tree.remove(Box::point({2, 2}), 3);
    assert(tree.size() == 2);
    assert(tree.isValid());

    std::stringstream binary(std::ios::in | std::ios::out | std::ios::binary);
    tree.saveBinary(binary);
    binary.seekg(0);
    QuadraticRTree<double, 2> loaded;
    loaded.loadBinary(binary);
    assert(loaded.size() == tree.size());
    assert(loaded.isValid());
}

void TestGraphSearch() {
    using Graph = UndirectedGraph<int, double, 2>;
    Graph graph;
    graph.addVertex(1, 1, Graph::Point{0, 0});
    graph.addVertex(2, 2, Graph::Point{1, 0});
    graph.addVertex(3, 3, Graph::Point{2, 0});
    graph.addVertex(4, 4, Graph::Point{1, 1});
    graph.addEdge(1, 2, 1.0);
    graph.addEdge(2, 3, 1.0);
    graph.addEdge(1, 4, 1.0);
    graph.addEdge(4, 3, 1.0);

    assert(graph.isValid());
    const auto bfs = BreadthFirstSearch(graph, 1, Ref{3});
    assert(bfs.found);
    assert(bfs.path.size() == 3);
    assert(bfs.cost == 2.0);

    const auto astar = AStarSearch(graph, 1, 3, ZeroHeuristic{});
    assert(astar.found);
    assert(astar.cost == 2.0);
    assert(astar.path.size() == 3);

    std::stringstream text;
    text << graph;
    Graph loaded;
    text >> loaded;
    assert(text);
    assert(loaded.isValid());
    assert(loaded.vertexCount() == graph.vertexCount());
    assert(loaded.edgeCount() == graph.edgeCount());
}

} // namespace

int main() {
    TestBPlusTree();
    TestRTree();
    TestGraphSearch();
}
