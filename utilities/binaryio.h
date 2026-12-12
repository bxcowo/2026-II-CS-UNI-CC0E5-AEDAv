#ifndef __BINARYIO_H__
#define __BINARYIO_H__

/**
 * @file binaryio.h
 * @brief Serializacion binaria minima para la persistencia de los arboles paginados.
 * @ingroup persistence
 */

#include <cstdint>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "../containers/GeneralNode.h"

/**
 * @defgroup persistence Persistencia
 * @brief Lectura y escritura binaria de valores, nodos y paginas.
 *
 * El formato usa el orden de bytes de la maquina que escribe (no es portable
 * entre arquitecturas con distinto endianness) y esta pensado para guardar y
 * recargar un arbol en el mismo equipo.
 */

/**
 * @brief Lee o escribe un valor de tipo @p T en un stream binario.
 * @ingroup persistence
 *
 * La version general cubre los tipos trivialmente copiables (enteros,
 * flotantes, `std::array`, `Rect`, ...), que se copian byte a byte.
 * Otros tipos necesitan una especializacion, como la de `std::string`.
 *
 * @tparam T tipo a serializar.
 */
template <typename T, typename Enable = void>
struct BinaryIO {
    static_assert(std::is_trivially_copyable_v<T>,
                  "BinaryIO<T>: especialice BinaryIO para tipos no trivialmente copiables");

    /// Escribe los bytes de @p value.
    static void write(std::ostream& os, const T& value) {
        os.write(reinterpret_cast<const std::ostream::char_type*>(&value), sizeof(T));
    }

    /// Lee @p value; lanza `std::runtime_error` si el stream se termina.
    static void read(std::istream& is, T& value) {
        if (!is.read(reinterpret_cast<std::istream::char_type*>(&value), sizeof(T)))
            throw std::runtime_error("BinaryIO: fin de archivo inesperado");
    }
};

/**
 * @brief Especializacion para `std::string`: longitud (64 bits) seguida de los bytes.
 * @ingroup persistence
 */
template <>
struct BinaryIO<std::string> {
    /// Escribe la longitud y luego los caracteres.
    static void write(std::ostream& os, const std::string& value) {
        BinaryIO<std::uint64_t>::write(os, value.size());
        os.write(value.data(), static_cast<std::streamsize>(value.size()));
    }

    /// Lee la longitud y luego los caracteres.
    static void read(std::istream& is, std::string& value) {
        std::uint64_t length = 0;
        BinaryIO<std::uint64_t>::read(is, length);
        value.resize(length);
        if (length && !is.read(value.data(), static_cast<std::streamsize>(length)))
            throw std::runtime_error("BinaryIO: cadena truncada");
    }
};

/**
 * @brief Especializacion para `GeneralNode<T>`: el valor seguido de su `Ref`.
 * @ingroup persistence
 */
template <typename T>
struct BinaryIO<GeneralNode<T>> {
    /// Escribe valor y referencia.
    static void write(std::ostream& os, const GeneralNode<T>& node) {
        BinaryIO<T>::write(os, node.getValue());
        BinaryIO<Ref>::write(os, node.getRef());
    }

    /// Lee valor y referencia y reconstruye el nodo.
    static void read(std::istream& is, GeneralNode<T>& node) {
        T   value{};
        Ref ref{};
        BinaryIO<T>::read(is, value);
        BinaryIO<Ref>::read(is, ref);
        node = GeneralNode<T>(value, ref);
    }
};

/// Atajo: escribe @p value con la especializacion adecuada de BinaryIO.
/// @ingroup persistence
template <typename T>
void WriteBinary(std::ostream& os, const T& value) { BinaryIO<T>::write(os, value); }

/// Atajo: lee @p value con la especializacion adecuada de BinaryIO.
/// @ingroup persistence
template <typename T>
void ReadBinary(std::istream& is, T& value) { BinaryIO<T>::read(is, value); }

#endif // __BINARYIO_H__
