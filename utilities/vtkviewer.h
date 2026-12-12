#ifndef __VTKVIEWER_H__
#define __VTKVIEWER_H__

/**
 * @file vtkviewer.h
 * @brief Visualizacion con VTK de los arboles paginados y de los MBR del R-tree.
 * @ingroup visualization
 *
 * Solo se compila si se define @c AED_WITH_VTK (lo hace CMake cuando encuentra VTK 9).
 */

#ifdef AED_WITH_VTK

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkGraphLayoutView.h>
#include <vtkIntArray.h>
#include <vtkInteractorStyleImage.h>
#include <vtkLookupTable.h>
#include <vtkMutableDirectedGraph.h>
#include <vtkNew.h>
#include <vtkPNGWriter.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkStringArray.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkUnsignedCharArray.h>
#include <vtkViewTheme.h>
#include <vtkWindowToImageFilter.h>

#include "../types.h"

/**
 * @name Tipos de la API de VTK
 * VTK recibe enteros y tiempos con tipos fijos; estos aliases les dan nombre.
 * Las magnitudes geometricas usan Real (types.h).
 * @{
 */
using Pixel      = int;            ///< Tamanos y posiciones en pantalla, tamano de fuente.
using VtkInt     = int;            ///< Valores de vtkIntArray e ids de timers.
using Millis     = unsigned long;  ///< Duracion en milisegundos (timers de VTK).
using VtkEventId = unsigned long;  ///< Id de evento en los callbacks de VTK.
/** @} */

/**
 * @defgroup visualization Visualizacion
 * @brief Visor VTK de arboles (grafo nodo-enlace) y de rectangulos del R-tree.
 *
 * Cada funcion puede abrir una ventana interactiva, guardar un PNG o ambas
 * cosas. Para ejecutar sin pantalla (CI) se puede usar `xvfb-run`.
 */

/// Opciones comunes de los visores. @ingroup visualization
struct VtkViewOptions {
    std::string title;              ///< Titulo dibujado en la ventana.
    std::string pngPath;            ///< Si no esta vacio, se guarda un PNG.
    bool        interactive = false;///< true para abrir una ventana interactiva.
    Pixel       width  = 1400;      ///< Ancho en pixeles.
    Pixel       height = 900;       ///< Alto en pixeles.
};

/**
 * @brief true si la variable de entorno @c AED_VTK_INTERACTIVE vale 1.
 * @ingroup visualization
 *
 * Las demos generan solo PNG por defecto para no bloquear la ejecucion; con
 * `AED_VTK_INTERACTIVE=1 ./main` ademas abren las ventanas.
 */
inline bool VtkInteractiveRequested() {
    const auto* value = std::getenv("AED_VTK_INTERACTIVE");
    return value && std::string(value) == "1";
}

/// Colores RGB por nivel (0 = hojas). @ingroup visualization
inline const std::array<std::uint8_t, 3>& VtkLevelColor(size_t level) {
    static const std::array<std::array<std::uint8_t, 3>, 6> kPalette = {{
        {{ 46, 134, 193}},  // azul
        {{231,  76,  60}},  // rojo
        {{ 39, 174,  96}},  // verde
        {{243, 156,  18}},  // naranja
        {{142,  68, 173}},  // morado
        {{ 22, 160, 133}},  // turquesa
    }};
    return kPalette[level % kPalette.size()];
}

namespace vtkviewer_detail {

/// Agrega un titulo en la esquina superior izquierda.
inline void AddTitle(vtkRenderer* renderer, const std::string& title, Pixel height) {
    if (title.empty()) return;
    vtkNew<vtkTextActor> text;
    text->SetInput(title.c_str());
    text->GetTextProperty()->SetFontSize(22);
    text->GetTextProperty()->SetColor(0.1, 0.1, 0.1);
    text->GetTextProperty()->BoldOn();
    text->SetDisplayPosition(16, height - 40);
    renderer->AddActor2D(text);
}

/// Guarda en @p path lo que muestra @p window.
inline void SavePNG(vtkRenderWindow* window, const std::string& path) {
    vtkNew<vtkWindowToImageFilter> capture;
    capture->SetInput(window);
    capture->SetInputBufferTypeToRGB();
    capture->ReadFrontBufferOff();
    capture->Update();

    vtkNew<vtkPNGWriter> writer;
    writer->SetFileName(path.c_str());
    writer->SetInputConnection(capture->GetOutputPort());
    writer->Write();
}

/// Renderiza, guarda el PNG si se pidio y abre la ventana si es interactivo.
inline void Present(vtkRenderWindow* window, vtkRenderWindowInteractor* interactor, const VtkViewOptions& options) {
    window->SetSize(options.width, options.height);
    window->SetWindowName(options.title.c_str());
    if (!options.interactive) window->SetOffScreenRendering(1);
    window->Render();

    if (!options.pngPath.empty()) SavePNG(window, options.pngPath);

    if (options.interactive && interactor) {
        interactor->Initialize();
        interactor->Start();
    }
}

} // namespace vtkviewer_detail

/**
 * @brief Dibuja un arbol paginado como grafo nodo-enlace (una caja de texto por pagina).
 * @ingroup visualization
 *
 * Funciona con cualquier arbol derivado de BasePagedTree: usa forEachPage()
 * para recorrer las paginas y pageLabel() como etiqueta. Las hojas se ubican
 * de izquierda a derecha segun su ancho y cada pagina interna queda centrada
 * sobre sus hijos; el color indica la profundidad.
 *
 * Si las paginas tienen @c m_next (arbol B+), tambien se dibuja la lista de
 * hojas con aristas de otro color.
 *
 * El ancho de la ventana crece si las etiquetas no caben en @c options.width.
 *
 * @tparam Tree    arbol derivado de BasePagedTree.
 * @tparam Labeler funcion `std::string(const Page&)`; por defecto Tree::pageLabel().
 * @param tree    arbol a dibujar.
 * @param options titulo, PNG de salida y modo interactivo.
 * @param labeler etiqueta alternativa de cada pagina (opcional).
 */
template <typename Tree, typename Labeler = std::nullptr_t>
void ShowTreeGraph(const Tree& tree, VtkViewOptions options, Labeler labeler = nullptr) {
    using Page = typename Tree::Page;

    struct Item {
        const Page* page;
        const Page* parent;
        size_t      depth;
        std::string label;
        Real      x = 0;
    };
    std::vector<Item> items;
    tree.forEachPage([&](const Page& page, size_t depth, const Page* parent) {
        std::string label;
        if constexpr (std::is_null_pointer_v<Labeler>) label = tree.pageLabel(page);
        else label = labeler(page);
        items.push_back({&page, parent, depth, std::move(label)});
    });
    if (items.empty()) return;

    // Hojas de izquierda a derecha (el preorden las visita en ese orden)
    constexpr Real kCharWidth = 1.0, kGap = 3.0;
    Real cursor = 0;
    size_t maxDepth = 0;
    for (auto& item : items) {
        maxDepth = std::max(maxDepth, item.depth);
        if (item.page->childCount() != 0) continue;
        const Real width = kCharWidth * Real(item.label.size());
        item.x = cursor + width / 2;
        cursor += width + kGap;
    }
    // Separacion vertical proporcional al ancho para que el dibujo no quede aplastado
    const Real kLevelGap = std::max(6.0, cursor * 0.35 / Real(maxDepth + 1));
    // ~10 px por caracter con la fuente de 15 pt: se ensancha la ventana si no alcanza
    options.width = std::max(options.width, Pixel(cursor * 10.0) + 160);

    // Paginas internas centradas sobre sus hijos (de abajo hacia arriba)
    std::unordered_map<const Page*, size_t> index;
    for (size_t i = 0; i < items.size(); ++i) index[items[i].page] = i;
    for (size_t i = items.size(); i-- > 0; ) {
        const Page* page = items[i].page;
        if (page->childCount() == 0) continue;
        const Real first = items[index[page->child(0)]].x;
        const Real last  = items[index[page->child(page->childCount() - 1)]].x;
        items[i].x = (first + last) / 2;
    }

    vtkNew<vtkMutableDirectedGraph> graph;
    vtkNew<vtkPoints>      points;
    vtkNew<vtkStringArray> labels;
    vtkNew<vtkIntArray>    depths;
    vtkNew<vtkIntArray>    kinds;
    labels->SetName("label");
    depths->SetName("depth");
    kinds->SetName("kind");

    for (const auto& item : items) {
        graph->AddVertex();
        points->InsertNextPoint(item.x, -kLevelGap * Real(item.depth), 0.0);
        labels->InsertNextValue(item.label);
        depths->InsertNextValue(VtkInt(item.depth));
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i].parent) continue;
        graph->AddEdge(vtkIdType(index[items[i].parent]), vtkIdType(i));
        kinds->InsertNextValue(0);
    }
    if constexpr (requires(const Page& p) { p.m_next; }) {
        for (size_t i = 0; i < items.size(); ++i) {
            const Page* next = items[i].page->m_next;
            if (items[i].page->childCount() == 0 && next && index.count(next)) {
                graph->AddEdge(vtkIdType(i), vtkIdType(index[next]));
                kinds->InsertNextValue(1);
            }
        }
    }

    graph->SetPoints(points);
    graph->GetVertexData()->AddArray(labels);
    graph->GetVertexData()->AddArray(depths);
    graph->GetEdgeData()->AddArray(kinds);

    vtkNew<vtkGraphLayoutView> view;
    view->AddRepresentationFromInput(graph);
    view->SetLayoutStrategyToPassThrough();
    view->SetVertexLabelArrayName("label");
    view->VertexLabelVisibilityOn();
    view->SetVertexColorArrayName("depth");
    view->ColorVerticesOn();
    view->SetEdgeColorArrayName("kind");
    view->ColorEdgesOn();

    // Colores de vertices por profundidad (las hojas con el color del nivel 0)

    vtkNew<vtkLookupTable> vertexColors;
    vertexColors->SetNumberOfTableValues(vtkIdType(maxDepth + 1));
    vertexColors->SetRange(0, Real(std::max<size_t>(maxDepth, 1)));
    for (size_t d = 0; d <= maxDepth; ++d) {
        const auto& rgb = VtkLevelColor(maxDepth - d);
        vertexColors->SetTableValue(vtkIdType(d), rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
    }
    vertexColors->Build();

    // Aristas: gris para padre-hijo y rojo para la lista de hojas
    vtkNew<vtkLookupTable> edgeColors;
    edgeColors->SetNumberOfTableValues(2);
    edgeColors->SetRange(0, 1);
    edgeColors->SetTableValue(0, 0.45, 0.45, 0.45);
    edgeColors->SetTableValue(1, 0.90, 0.30, 0.20);
    edgeColors->Build();

    vtkNew<vtkViewTheme> theme;
    theme->SetBackgroundColor(1.0, 1.0, 1.0);
    theme->SetBackgroundColor2(1.0, 1.0, 1.0);
    theme->SetPointSize(14);
    theme->SetLineWidth(2);
    theme->SetPointLookupTable(vertexColors);
    theme->SetCellLookupTable(edgeColors);
    theme->ScalePointLookupTableOff();
    theme->ScaleCellLookupTableOff();
    theme->GetPointTextProperty()->SetColor(0.05, 0.05, 0.05);
    theme->GetPointTextProperty()->SetFontSize(15);
    theme->GetPointTextProperty()->BoldOn();
    theme->GetPointTextProperty()->SetJustificationToCentered();
    theme->GetPointTextProperty()->SetVerticalJustificationToBottom();
    view->ApplyViewTheme(theme);

    vtkviewer_detail::AddTitle(view->GetRenderer(), options.title, options.height);
    view->ResetCamera();

    // Camara ortografica ajustada al rectangulo del contenido (ResetCamera usa la
    // esfera envolvente y deja mucho espacio vacio en arboles anchos)
    const Real contentWidth  = std::max(cursor, 1.0);
    const Real contentHeight = kLevelGap * Real(maxDepth);
    const Real aspect        = Real(options.width) / Real(options.height);
    vtkCamera* camera = view->GetRenderer()->GetActiveCamera();
    camera->ParallelProjectionOn();
    camera->SetFocalPoint(contentWidth / 2, -contentHeight / 2, 0.0);
    camera->SetPosition(contentWidth / 2, -contentHeight / 2, 1.0);
    camera->SetViewUp(0.0, 1.0, 0.0);
    camera->SetParallelScale(0.5 * std::max(contentHeight + 2 * kLevelGap / 3, (contentWidth + 2 * kGap) / aspect) * 1.08);
    view->GetRenderer()->ResetCameraClippingRange();
    vtkviewer_detail::Present(view->GetRenderWindow(), view->GetInteractor(), options);
}

/**
 * @brief Dibuja los rectangulos de un R-tree: objetos de las hojas y MBR por nivel.
 * @ingroup visualization
 *
 * - Los objetos (entradas de las hojas) se rellenan con un color suave.
 * - Los MBR de las paginas internas se dibujan como contornos, con un color y
 *   un grosor por nivel (los niveles altos, mas gruesos).
 *
 * En 2D se usa una vista ortografica; en 3D se dibujan las aristas de cada
 * caja. Con mas de 3 dimensiones solo se muestran las tres primeras.
 *
 * @tparam Tree BaseRTree.
 * @param tree    R-tree a dibujar.
 * @param options titulo, PNG de salida y modo interactivo.
 */
template <typename Tree>
void ShowRTreeBoxes(const Tree& tree, const VtkViewOptions& options) {
    using Page = typename Tree::Page;
    using Box  = typename Tree::Box;
    constexpr size_t Dim = Box::dimension;

    struct Entry { Box box; size_t level; bool object; };
    std::vector<Entry> entries;
    size_t topLevel = 0;
    tree.forEachPage([&](const Page& page, size_t, const Page*) {
        topLevel = std::max(topLevel, page.m_level);
        for (size_t i = 0; i < page.m_count; ++i)
            entries.push_back({page.m_keys[i].getValue(), page.m_level, page.m_isLeaf});
    });
    if (entries.empty()) return;

    auto coord = [&](const Box& box, bool high, size_t d, size_t level) -> Real {
        if (d < Dim) return Real(high ? box.hi[d] : box.lo[d]);
        if constexpr (Dim == 1) if (d == 1) return Real(level);
        return 0.0;
    };

    vtkNew<vtkRenderer> renderer;
    renderer->SetBackground(1.0, 1.0, 1.0);

    // Un actor por nivel: objetos rellenos (nivel 0) y contornos de MBR
    for (size_t level = 0; level <= topLevel + 1; ++level) {
        const bool objects = level == 0;
        vtkNew<vtkPoints>    points;
        vtkNew<vtkCellArray> cells;

        for (const auto& entry : entries) {
            if (objects ? !entry.object : (entry.object || entry.level != level)) continue;
            const Box& b = entry.box;

            if constexpr (Dim >= 3) {
                vtkIdType id[8];
                for (size_t c = 0; c < 8; ++c)
                    id[c] = points->InsertNextPoint(coord(b, c & 1, 0, level), coord(b, c & 2, 1, level), coord(b, c & 4, 2, level));
                static constexpr std::array<std::array<size_t, 2>, 12> kEdges{{{0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7}}};
                for (const auto& e : kEdges) {
                    vtkIdType line[2] = {id[e[0]], id[e[1]]};
                    cells->InsertNextCell(2, line);
                }
            } else {
                const Real z = objects ? 0.0 : 0.001 * Real(level);
                vtkIdType id[4];
                id[0] = points->InsertNextPoint(coord(b, false, 0, level), coord(b, false, 1, level), z);
                id[1] = points->InsertNextPoint(coord(b, true,  0, level), coord(b, false, 1, level), z);
                id[2] = points->InsertNextPoint(coord(b, true,  0, level), coord(b, true,  1, level), z);
                id[3] = points->InsertNextPoint(coord(b, false, 0, level), coord(b, true,  1, level), z);
                if (objects) {
                    cells->InsertNextCell(4, id);
                } else {
                    vtkIdType loop[5] = {id[0], id[1], id[2], id[3], id[0]};
                    cells->InsertNextCell(5, loop);
                }
            }
        }
        if (cells->GetNumberOfCells() == 0) continue;

        vtkNew<vtkPolyData> data;
        data->SetPoints(points);
        if (objects && Dim < 3) data->SetPolys(cells);
        else data->SetLines(cells);

        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(data);
        vtkNew<vtkActor> actor;
        actor->SetMapper(mapper);

        const auto& rgb = VtkLevelColor(level);
        actor->GetProperty()->SetColor(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
        if (objects) {
            actor->GetProperty()->SetOpacity(Dim < 3 ? 0.35 : 0.8);
            actor->GetProperty()->SetLineWidth(1.0);
        } else {
            actor->GetProperty()->SetLineWidth(1.5 + 1.5 * Real(level));
        }
        renderer->AddActor(actor);
    }

    // Leyenda: un texto por nivel con su color
    for (size_t level = 0; level <= topLevel; ++level) {
        vtkNew<vtkTextActor> text;
        const std::string label = level == 0 ? "objetos (hojas)" : "MBR nivel " + std::to_string(level);
        text->SetInput(label.c_str());
        const auto& rgb = VtkLevelColor(level);
        text->GetTextProperty()->SetColor(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
        text->GetTextProperty()->SetFontSize(16);
        text->GetTextProperty()->BoldOn();
        text->SetDisplayPosition(16, 16 + Pixel(level) * 22);
        renderer->AddActor2D(text);
    }
    vtkviewer_detail::AddTitle(renderer, options.title, options.height);

    vtkNew<vtkRenderWindow> window;
    window->AddRenderer(renderer);
    vtkNew<vtkRenderWindowInteractor> interactor;
    interactor->SetRenderWindow(window);

    if constexpr (Dim < 3) {
        renderer->GetActiveCamera()->ParallelProjectionOn();
        vtkNew<vtkInteractorStyleImage> style;
        interactor->SetInteractorStyle(style);
    } else {
        renderer->GetActiveCamera()->Azimuth(30);
        renderer->GetActiveCamera()->Elevation(25);
    }
    renderer->ResetCamera();
    renderer->GetActiveCamera()->Zoom(0.9);

    vtkviewer_detail::Present(window, interactor, options);
}

#endif // AED_WITH_VTK

#endif // __VTKVIEWER_H__
