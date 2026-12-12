#ifndef __GEOMETRY_H__
#define __GEOMETRY_H__

/**
 * @file geometry.h
 * @brief Rectangulos alineados a los ejes (MBR) en @c Dim dimensiones.
 * @ingroup geometry
 */

#include <algorithm>
#include <array>
#include <cstddef>
#include <istream>
#include <ostream>
#include <type_traits>

#include "../types.h"

/**
 * @defgroup geometry Geometria
 * @brief Tipos geometricos usados por el R-tree.
 */

/**
 * @brief Rectangulo alineado a los ejes en @p Dim dimensiones (hiper-rectangulo).
 * @ingroup geometry
 *
 * Se usa como clave del R-tree y como MBR (*minimum bounding rectangle*) de sus
 * paginas. Un punto es un rectangulo con @c lo == @c hi.
 *
 * Formato de texto: `<lo_0 ... lo_{Dim-1} hi_0 ... hi_{Dim-1}>`, por ejemplo
 * `<1 2 5 7>` en 2D. Es compatible con la lectura `(valor,ref)` de GeneralNode.
 *
 * @tparam T   tipo de coordenada (aritmetico).
 * @tparam Dim numero de dimensiones (>= 1).
 *
 * @invariant `lo[d] <= hi[d]` en toda dimension @c d.
 */
template <typename T, size_t Dim = 2>
struct Rect {
    static_assert(std::is_arithmetic_v<T>, "Rect: la coordenada debe ser numerica");
    static_assert(Dim >= 1, "Rect: se necesita al menos una dimension");

    using coord_type = T;                       ///< Tipo de coordenada.
    using Point      = std::array<T, Dim>;      ///< Punto en Dim dimensiones.
    static constexpr size_t dimension = Dim;    ///< Numero de dimensiones.

    Point lo{};  ///< Esquina minima.
    Point hi{};  ///< Esquina maxima.

    /// Rectangulo degenerado que representa el punto @p p.
    static Rect point(const Point& p) { return Rect{p, p}; }

    /// Rectangulo entre dos esquinas cualesquiera (se ordenan por dimension).
    static Rect box(const Point& a, const Point& b) {
        Rect r;
        for (size_t d = 0; d < Dim; ++d) {
            r.lo[d] = std::min(a[d], b[d]);
            r.hi[d] = std::max(a[d], b[d]);
        }
        return r;
    }

    /// Longitud del lado en la dimension @p d.
    Real extent(size_t d) const { return Real(hi[d]) - Real(lo[d]); }

    /// Area (o volumen): producto de los lados.
    Real area() const {
        Real result = 1.0;
        for (size_t d = 0; d < Dim; ++d) result *= extent(d);
        return result;
    }

    /// Margen: suma de los lados (criterio del R*-tree).
    Real margin() const {
        Real result = 0.0;
        for (size_t d = 0; d < Dim; ++d) result += extent(d);
        return result;
    }

    /// Menor rectangulo que cubre a este y a @p other.
    Rect merged(const Rect& other) const {
        Rect r;
        for (size_t d = 0; d < Dim; ++d) {
            r.lo[d] = std::min(lo[d], other.lo[d]);
            r.hi[d] = std::max(hi[d], other.hi[d]);
        }
        return r;
    }

    /// Crece hasta cubrir @p other.
    void expand(const Rect& other) { *this = merged(other); }

    /// Cuanto aumenta el area si el rectangulo debe cubrir tambien a @p other.
    Real enlargement(const Rect& other) const { return merged(other).area() - area(); }

    /// true si comparten al menos un punto (los bordes cuentan).
    bool overlaps(const Rect& other) const {
        for (size_t d = 0; d < Dim; ++d)
            if (other.hi[d] < lo[d] || hi[d] < other.lo[d]) return false;
        return true;
    }

    /// true si @p other queda completamente dentro de este rectangulo.
    bool contains(const Rect& other) const {
        for (size_t d = 0; d < Dim; ++d)
            if (other.lo[d] < lo[d] || hi[d] < other.hi[d]) return false;
        return true;
    }

    /// Centro del rectangulo.
    std::array<Real, Dim> center() const {
        std::array<Real, Dim> c{};
        for (size_t d = 0; d < Dim; ++d) c[d] = (Real(lo[d]) + Real(hi[d])) / 2.0;
        return c;
    }

    /// Igualdad coordenada a coordenada.
    bool operator==(const Rect&) const = default;

    /// Escribe `<lo... hi...>`.
    friend std::ostream& operator<<(std::ostream& os, const Rect& r) {
        os << '<';
        for (size_t d = 0; d < Dim; ++d) os << (d ? " " : "") << r.lo[d];
        for (size_t d = 0; d < Dim; ++d) os << ' ' << r.hi[d];
        return os << '>';
    }

    /// Lee `<lo... hi...>`; las esquinas se normalizan con box().
    friend std::istream& operator>>(std::istream& is, Rect& r) {
        std::istream::char_type open{}, close{};
        Point a{}, b{};
        is >> open;
        for (size_t d = 0; d < Dim; ++d) is >> a[d];
        for (size_t d = 0; d < Dim; ++d) is >> b[d];
        is >> close;
        if (open != '<' || close != '>') is.setstate(std::ios::failbit);
        else r = box(a, b);
        return is;
    }
};

/**
 * @brief Orden lexicografico de rectangulos (primero @c lo, luego @c hi).
 * @ingroup geometry
 *
 * Un R-tree no tiene un orden total natural; este comparador solo sirve para
 * ordenar resultados de forma estable (demos y pruebas).
 */
template <typename T, size_t Dim>
struct RectLess {
    /// true si @p a va antes que @p b.
    bool operator()(const Rect<T, Dim>& a, const Rect<T, Dim>& b) const {
        if (a.lo != b.lo) return a.lo < b.lo;
        return a.hi < b.hi;
    }
};

#endif // __GEOMETRY_H__
