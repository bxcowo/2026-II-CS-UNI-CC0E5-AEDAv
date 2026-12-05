# Arboles paginados y grafos {#mainpage}

Esta documentacion cubre dos familias de estructuras. La primera son los arboles paginados:

- el **arbol B** (BaseBTree),
- el **arbol B+** (BaseBPlusTree)
- y el **R-tree** (BaseRTree).

Los tres comparten la base BasePagedTree. Esa base aporta tres cosas comunes:

- persistencia binaria,
- concurrencia lectores/escritor,
- impresion y visualizacion.

La segunda es el grafo general (BaseGraph), con los algoritmos BFS, DFS y A*
y la animacion de su ejecucion. Esta descrito en la seccion [Grafos](#grafos).

## Jerarquia

```
GeneralContainer<Traits, Mixins...>
  └── BasePagedTree<Traits, Mixins...>      estado, locks, persistencia, PrintVertical
        ├── BaseBTree        (BTreePage)    claves en todas las paginas
        ├── BaseBPlusTree    (BPlusPage)    elementos solo en hojas enlazadas
        └── BaseRTree        (RTreePage)    rectangulos y MBR (Guttman, 1984)

KeyedPage<Derived, T>  (CRTP: busqueda binaria, insertAt/eraseAt, rotaciones, fusion)
  ├── BTreePage<T>
  └── BPlusPage<T>     + m_prev / m_next y splitLeaf() (copy-up)
```

Cada arbol se configura con un *traits*, como el resto del repositorio. El
traits define el tipo de pagina, el iterador y el comparador. Por ejemplo:

- BTreeAscTraits y BTreeDescTraits,
- BPlusTreeAscTraits y BPlusTreeDescTraits,
- RTreeTraits<T, Dim, Split>.

## Arbol B+

- Las paginas internas solo guardan **separadores**, que son copias usadas para guiar la busqueda.
- Los elementos viven en las hojas, que forman una lista doblemente enlazada.
- Al partir una **hoja**, el separador se **copia** hacia arriba (*copy-up*). Al
  partir una **pagina interna**, la mediana **sube** y deja ese nivel (*push-up*).
- La consulta `range(lo, hi, f)` cuesta O(log n + k) porque recorre la lista de hojas.
- Admite duplicados. Las claves del hijo `i` cumplen `sep[i-1] <= k <= sep[i]`.

## R-tree

El R-tree implementa los algoritmos del articulo de Guttman:

- **ChooseLeaf**: baja por el hijo cuyo MBR necesita la menor ampliacion (desempate: menor area).
- **SplitNode**, con dos politicas intercambiables:
  - QuadraticSplit, O(M^2): PickSeeds por el area desperdiciada y PickNext por la mayor preferencia;
  - LinearSplit, O(M·Dim): seeds por la separacion normalizada.
- **AdjustTree**: ajusta los MBR hacia la raiz y propaga los splits.
- **Delete / CondenseTree**: las paginas con menos de `m` entradas se eliminan
  y sus entradas se **reinsertan en su nivel original**.

El valor de `m` es `ceil(0.4 M)`, acotado a `M/2`. El arbol es N-dimensional:
Rect<T, Dim> funciona en 2D, 3D o mas dimensiones.

## Concurrencia

Hay dos mutex:

- el `recursive_mutex` de ContainerCore, que usan los mixins al recorrer el contenedor;
- un `std::shared_mutex`, que separa a los lectores de los escritores.

Los lectores (`find`, `range`, `search`, `size`, `saveBinary`, ...) pueden
ejecutarse en paralelo. Los escritores toman primero el mutex recursivo y luego
el exclusivo, siempre en ese orden, lo que evita interbloqueos.

Ademas, un escritor que espera tiene **preferencia** sobre los lectores nuevos.
Sin esa regla, el `shared_mutex` de glibc, que favorece a los lectores, podria
dejar al escritor esperando indefinidamente.

La demo `DemoTreeConcurrency` ejecuta 5 escritores y 5 lectores sobre cada
arbol. Se valida con ThreadSanitizer (`cmake -DAED_TSAN=ON`).

## Persistencia

- **Texto**: `operator<<` / `operator>>` con el formato `[(valor,ref),...]` que
  usa todo el repositorio. Al leer se reinsertan los elementos, asi que la forma del arbol puede cambiar.
- **Binario**: `saveBinary(os)` / `loadBinary(is)`, en preorden. Conserva la forma exacta del arbol.
  - La cabecera tiene una etiqueta por tipo de arbol (`BTR1`, `BPT1`, `RTR1`), la version, el orden, el numero de elementos y `sizeof(value_type)`.
  - Si el archivo no corresponde, esta truncado o no cumple las invariantes, se lanza `std::runtime_error` y el arbol queda intacto.
  - El formato usa el *endianness* de la maquina que lo escribe.

## Visualizacion con VTK

utilities/vtkviewer.h se compila solo con `AED_WITH_VTK`. CMake lo define
cuando encuentra VTK 9. Ofrece dos visores:

- ShowTreeGraph(): dibuja cualquier arbol paginado como grafo nodo-enlace. En el B+ tambien dibuja la lista de hojas.
- ShowRTreeBoxes(): dibuja los objetos y los MBR por nivel, en 2D o en 3D.

\image html btree.png "Arbol B de orden 3 con 1..20"
\image html bplustree.png "Arbol B+ de orden 4 con 1..20; en rojo, la lista de hojas"
\image html rtree.png "R-tree 2D (M = 5): objetos y MBR por nivel"
\image html rtree_graph.png "Paginas de un R-tree 2D (M = 4)"
\image html rtree3d.png "R-tree 3D (M = 5)"

## Grafos {#grafos}

BaseGraph es una estructura separada de los arboles. Comparte con ellos el
patron de *traits* y mixins, la persistencia y el lock lectores/escritor
(WriterPreferringRWLock).

| Alias | Descripcion |
|---|---|
| `UndirectedGraph<V, W = double, Dim = 2>` | Grafo no dirigido ponderado |
| `DirectedGraph<V, W = double, Dim = 2>` | Grafo dirigido ponderado |

Sobre la estructura:

- **Vertices**: cada uno es un GeneralNode<V>. Su `Ref` es el identificador y
  puede tener una posicion opcional en `Dim` dimensiones.
  - `addVertex(valor, ref, pos)`
  - `removeVertex(ref)`, que tambien quita las aristas incidentes
- **Aristas**: tienen peso. No hay aristas paralelas: volver a agregar una arista actualiza su peso.
  - `addEdge(u, v, w)`
  - `removeEdge(u, v)`
  - `weight(u, v)`
  - `neighbors(u)`
- **Persistencia en texto**: una linea por vertice o arista. Los strings van entre
  comillas y los numeros con precision completa. El formato no depende del estado del stream.
- **Persistencia binaria**: `saveBinary` / `loadBinary` con la etiqueta `GRF1`. Tambien
  conserva el orden de las listas de adyacencia.

### Algoritmos (graphsearch.h)

Los algoritmos son funciones libres, independientes de la visualizacion. Cada uno
se ejecuta completo con el lock de lector tomado, asi que ve un estado
consistente aunque otros hilos escriban.

| Algoritmo | Que encuentra | Complejidad |
|---|---|---|
| BreadthFirstSearch() | Camino con menos aristas | O(V + E) |
| DepthFirstSearch() | Arbol DFS (iterativo, mismo orden que el recursivo) | O(V + E) |
| AStarSearch() | Camino de costo minimo con `f = g + h` | O(E log V) |

Detalles de A*:

- La heuristica por defecto es la distancia euclidiana entre las posiciones (EuclideanHeuristic).
- Con ZeroHeuristic, A* se comporta como Dijkstra.
- Reabre los vertices cuando encuentra un camino mejor, asi que es optima con
  cualquier heuristica admisible.
- Rechaza los pesos negativos.

Cada algoritmo avisa sus pasos a un *observador*, que es cualquier invocable
`void(const SearchEvent&)`. Los eventos posibles son descubrir, visitar,
relajar, terminar y camino. EventRecorder los guarda para reproducirlos despues:

```cpp
EventRecorder recorder;
auto result = AStarSearch(graph, origen, meta, EuclideanHeuristic{}, recorder);
AnimateSearch(graph, recorder.events(), options);   // o todo junto: VisualizeAStar(...)
```

### Visualizacion y animacion (graphviewer.h)

- ShowGraph(): dibuja vertices, aristas, valores y pesos. En los grafos dirigidos
  agrega flechas. Si los vertices no tienen posicion, usa un layout automatico.
- AnimateSearch(): reproduce los eventos con un timer.
  - Colores de los vertices: gris sin visitar, amarillo frontera, rojo actual,
    azul cerrado y verde camino.
  - El arbol de busqueda se dibuja en naranja.
  - Sin ventana, aplica todos los eventos y guarda el estado final en un PNG.
- VisualizeBFS(), VisualizeDFS() y VisualizeAStar(): ejecutan el algoritmo y animan
  su ejecucion en un solo paso.

\image html graph.png "Grafo no dirigido con posiciones ilustrativas y pesos"
\image html graph_directed.png "Grafo dirigido con layout automatico"
\image html graph_astar_lima.png "A*: camino optimo (verde), arbol de busqueda (naranja), cerrados (azul) y frontera (amarillo)"
\image html graph_bfs.png "BFS en una grilla con paredes"
\image html graph_dfs.png "DFS: el camino del arbol DFS no es el mas corto"
\image html graph_astar.png "A* euclidiano: expande menos vertices que BFS y Dijkstra"

## Compilar y ejecutar

| Comando | Que hace |
|---|---|
| `make` / `make run` | Compila con g++, sin VTK, y ejecuta las demos |
| `make cmake` | Compila con CMake en `build/`, con VTK si esta disponible |
| `make vtk` | Compila con CMake y ejecuta `build/main` (genera los PNG) |
| `AED_VTK_INTERACTIVE=1 ./build/main` | Abre ademas las ventanas interactivas de VTK y las animaciones de las busquedas |
| `xvfb-run -a ./build/main` | Genera los PNG sin pantalla |
| `make docs` | Genera esta documentacion en `docs/html` |

## Referencias

- A. Guttman, *R-Trees: A Dynamic Index Structure for Spatial Searching*, SIGMOD 1984, pp. 47-57.
- D. Comer, *The Ubiquitous B-Tree*, ACM Computing Surveys 11(2), 1979 (seccion sobre B+).
- N. Beckmann, H.-P. Kriegel, R. Schneider, B. Seeger, *The R\*-tree*, SIGMOD 1990. Es la referencia del valor de `m` y queda como trabajo futuro: reinsercion forzada.
- P. E. Hart, N. J. Nilsson, B. Raphael, *A Formal Basis for the Heuristic Determination of Minimum Cost Paths*, IEEE Trans. SSC 4(2), 1968 (A*).
- T. H. Cormen et al., *Introduction to Algorithms*, cap. 20 (BFS y DFS).
- P. Lehman, S. B. Yao, *Efficient Locking for Concurrent Operations on B-Trees*, ACM TODS 6(4), 1981. Es una alternativa de concurrencia fina que no se implementa aqui.
