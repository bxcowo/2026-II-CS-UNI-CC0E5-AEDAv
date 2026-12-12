# B+ Tree, R-tree y Graph {#mainpage}

Esta documentación cubre exclusivamente tres estructuras del repositorio: el árbol B+, el R-tree y el grafo ponderado. Describe sus representaciones, operaciones, persistencia, concurrencia y visualización.

## Mapa de componentes

- `BasePagedTree`: infraestructura común a B+ y R-tree (páginas, bloqueos, persistencia binaria e impresión).
- `BaseBPlusTree`: páginas ordenadas y hojas doblemente enlazadas.
- `BaseRTree`: índice multidimensional con MBR y estrategias de división.
- `BaseGraph`: mapa de vértices y listas de adyacencia.
- `graphsearch.h`: BFS, DFS y A*, separado del visor.

\image html architecture_graphviz.png "Arquitectura de B+ Tree, R-tree y Graph generada con Graphviz"

## Tipos y aliases

El código no escribe tipos primitivos (`int`, `double`, `char`, ...) directamente: usa aliases con nombre, `size_t` para tamaños e índices, y tipos de la librería estándar. Los primitivos solo aparecen en la definición de cada alias y en `int main()`, que el estándar de C++ exige.

| Alias | Definición | Dónde está | Uso |
|---|---|---|---|
| `TX` | `int` | `types.h` | Valor de prueba de las estructuras en demos y pruebas |
| `TXX` | `long long` | `types.h` | Entero amplio (claves grandes, generadores de prueba) |
| `Ref` | `long long` | `types.h` | Identificador de cada elemento (y de cada vértice) |
| `Real` | `double` | `types.h` | Coordenadas, pesos, costos, áreas y distancias |
| `Index` | `int` | `types.h` | Posiciones, cantidades y niveles con signo en las páginas del `BTree` (sus bucles bajan hasta -1) |
| `CW` | `wchar_t` o `char` | `types.h` | Carácter según la arquitectura |
| `Pixel` | `int` | `utilities/vtkviewer.h` | Tamaños y posiciones en pantalla, tamaño de fuente |
| `VtkInt` | `int` | `utilities/vtkviewer.h` | Valores de `vtkIntArray` e ids de timers de VTK |
| `Millis` | `unsigned long` | `utilities/vtkviewer.h` | Duración de cada paso de la animación |
| `VtkEventId` | `unsigned long` | `utilities/vtkviewer.h` | Id de evento en los callbacks de VTK |

Además:

- Los parámetros de plantilla usan `Real` por defecto: `Rect<T = Real, Dim>`, `QuadraticRTree<T = Real, Dim>` y `Graph<V, W = Real, ...>`.
- Los textos fijos (etiquetas binarias `BPT1`/`RTR1`, nombres de split, eventos de búsqueda) son `std::string_view`.
- Los bytes de la persistencia binaria se leen y escriben con `std::istream::char_type` / `std::ostream::char_type`, y las cabeceras usan los enteros de ancho fijo `std::uint8_t`, `std::uint32_t` y `std::uint64_t`.
- Se mantienen `bool` (condiciones y banderas) y `size_t` (tamaños, órdenes, índices y la dimensión `Dim`).

## Árbol B+

Los valores se almacenan en las hojas; las páginas internas contienen separadores. Las hojas se conectan con `m_prev` y `m_next`, lo que permite recorrerlas en orden y ejecutar `range(lo, hi, visit)` en `O(log n + k)`.

Al insertar, un desbordamiento de hoja genera una página hermana y copia su primera clave como separador hacia el padre. Un desbordamiento interno promueve la mediana. Al borrar, `rebalance` presta entradas de un hermano o fusiona páginas, reparando los enlaces de las hojas.

- Implementación: `containers/bplustree.h`, `containers/keyedpage.h`.
- Persistencia binaria: etiqueta `BPT1`; al cargar o copiar se reconstruye la cadena de hojas.

\image html bplustree.png "Árbol B+ y recorrido enlazado de hojas"

## R-tree

El R-tree almacena rectángulos `Rect<T, Dim>`. Las hojas representan objetos; cada entrada interna guarda el MBR del hijo correspondiente. `chooseSubtree` elige la página cuyo MBR requiere menor ampliación.

Si una página excede su capacidad, `splitPage` selecciona `QuadraticSplit` o `LinearSplit`; `adjustTree` actualiza los MBR al subir y propaga las divisiones. `condenseTree` elimina páginas con ocupación insuficiente y reinserta sus entradas en el nivel original.

Las consultas `search`, `contained` y `searchPoint` podan subárboles cuando sus MBR no intersectan la ventana.

\image html rtree-insertion_graphviz.png "Flujo de inserción de una entrada en el R-tree, generado con Graphviz"
\image html rtree.png "Rectángulos indexados y MBR por nivel"
\image html rtree3d.png "R-tree en tres dimensiones"
\image html rtree_graph.png "Páginas y enlaces del R-tree"

## Grafo y algoritmos de búsqueda

`BaseGraph` guarda vértices en un mapa `Ref -> Vertex`; cada vértice contiene un valor, una posición opcional y una lista de aristas salientes con peso. En grafos no dirigidos se almacenan ambas direcciones; no se permiten aristas paralelas.

- **BFS:** cola FIFO; encuentra caminos con el menor número de aristas e ignora los pesos.
- **DFS:** pila explícita; obtiene un árbol de recorrido, no necesariamente el camino más corto.
- **A\*:** cola de prioridad por `f = g + h`; rechaza pesos negativos. `ZeroHeuristic` lo convierte en Dijkstra.

Los algoritmos notifican `SearchEvent` a un observador. `EventRecorder` registra los pasos y `AnimateSearch` los reproduce, evitando acoplar el algoritmo con VTK.

\image html graph-search_graphviz.png "Flujo de eventos desde BFS, DFS y A* hacia el visor, generado con Graphviz"
\image html graph.png "Grafo ponderado"
\image html graph_astar_lima.png "Búsqueda A* visualizada en el grafo"

## Persistencia

B+ y R-tree comparten `BinaryIO` y `BasePagedTree`:

- La persistencia textual serializa elementos y al leer los reinserta; no garantiza conservar la forma.
- `saveBinary`/`loadBinary` serializan páginas en preorden y preservan la forma. Las etiquetas son `BPT1` para B+ y `RTR1` para R-tree.
- Graph ofrece persistencia textual por registros de vértices/aristas y binaria con etiqueta `GRF1`; esta última conserva el orden de las listas de adyacencia.
- Las cargas validan el formato y las invariantes antes de sustituir los datos actuales.

El binario usa la representación y el endianness nativos de la máquina; está pensado para persistir en el mismo entorno.

## Concurrencia

`WriterPreferringRWLock` permite varios lectores simultáneos y prioriza a los escritores que esperan para evitar que nuevos lectores los posterguen indefinidamente. Los escritores toman primero el mutex recursivo del contenedor y después el lock exclusivo.

Las búsquedas de grafos y las consultas de rango/espaciales mantienen el lock de lectura durante el recorrido. Los callbacks de visita y observadores no deben modificar el contenedor ni solicitar otro lock sobre él.

## Compilar, probar y generar la documentación

Desde la raíz del repositorio:

```bash
make run                                  # demos en consola (sin VTK)
make vtk                                  # build con CMake y VTK; genera los PNG
AED_VTK_INTERACTIVE=1 ./build/main        # ademas abre las ventanas interactivas
g++ -std=c++23 -Wall -Wextra -Wpedantic -pthread tests/advanced_structures.cpp -o advanced_structures
./advanced_structures
make docs                                 # equivale a: doxygen Doxyfile
```

La salida HTML se genera en `docs/html/index.html`. Para los visores interactivos se requiere VTK 9; las imágenes de esta documentación se pueden consultar sin compilar el visor.
