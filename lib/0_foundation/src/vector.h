//
// The arithmetic on Vector3D
//

#ifndef NAVIPUTER_VECTOR_H
#define NAVIPUTER_VECTOR_H

#include <math.h>
#include <basic_types.h>

inline Vector3D operator+(const Vector3D& a, const Vector3D& b) {
    return { .x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z };
}

inline Vector3D& operator+=(Vector3D& a, const Vector3D& b) {
    a.x += b.x; a.y += b.y; a.z += b.z;
    return a;
}

inline Vector3D operator-(const Vector3D& a, const Vector3D& b) {
    return { .x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z };
}

inline Vector3D operator*(const Vector3D& v, double s) {
    return { .x = v.x * s, .y = v.y * s, .z = v.z * s };
}

inline Vector3D operator*(double s, const Vector3D& v) {
    return v * s; // so both `v * s` and `s * v` work
}

inline Vector3D operator/(const Vector3D& v, double s) {
    return { .x = v.x / s, .y = v.y / s, .z = v.z / s };
}

inline double dot(const Vector3D& a, const Vector3D& b) {
    return a.x*b.x + a.y*b.y + a.z*b.z;
}

inline double norm(const Vector3D& a) {
    return sqrt(dot(a, a));
}

inline Vector3D unit(const Vector3D& a) {
    return a / norm(a);
}

inline Vector3D cross(const Vector3D& a, const Vector3D& b) {
    return {
        a.y*b.z - a.z*b.y,
        a.z*b.x - a.x*b.z,
        a.x*b.y - a.y*b.x
    };
}

/*
 * v turned by the shortest rotation that carries the unit vector from onto the unit vector to: about their common
 * normal, by the angle between them, by Rodrigues' formula. v as it is if from and to are the same; undefined if they
 * are opposite.
 */
inline Vector3D rotate_onto(const Vector3D& v, const Vector3D& from, const Vector3D& to) {
    const Vector3D axis = cross(from, to);
    const double sine = norm(axis);
    const double cosine = dot(from, to);

    if (sine == 0) {
        return v;
    }

    const Vector3D k = axis / sine;

    return v * cosine + cross(k, v) * sine + k * (dot(k, v) * (1 - cosine));
}


#endif //NAVIPUTER_VECTOR_H
