// libm: soft-float AAPCS passes float and double arguments in core registers; wrap<> handles that.
#include <cmath>

#include "../imports.h"

namespace phx {
namespace {

double d_acos(double x) { return std::acos(x); }
float f_acos(float x) { return std::acos(x); }
float f_asin(float x) { return std::asin(x); }
double d_atan2(double y, double x) { return std::atan2(y, x); }
float f_atan2(float y, float x) { return std::atan2(y, x); }
float f_ceil(float x) { return std::ceil(x); }
double d_cos(double x) { return std::cos(x); }
float f_cos(float x) { return std::cos(x); }
double d_exp(double x) { return std::exp(x); }
float f_exp(float x) { return std::exp(x); }
double d_floor(double x) { return std::floor(x); }
float f_floor(float x) { return std::floor(x); }
double d_fmod(double x, double y) { return std::fmod(x, y); }
float f_fmod(float x, float y) { return std::fmod(x, y); }
double d_log(double x) { return std::log(x); }
double d_log10(double x) { return std::log10(x); }
float f_log(float x) { return std::log(x); }
double d_pow(double x, double y) { return std::pow(x, y); }
float f_pow(float x, float y) { return std::pow(x, y); }
double d_round(double x) { return std::round(x); }
double d_sin(double x) { return std::sin(x); }
float f_sin(float x) { return std::sin(x); }
double d_sqrt(double x) { return std::sqrt(x); }
float f_sqrt(float x) { return std::sqrt(x); }
float f_tan(float x) { return std::tan(x); }

Registrar reg({
    {"acos", wrap<&d_acos>}, {"acosf", wrap<&f_acos>}, {"asinf", wrap<&f_asin>}, {"atan2", wrap<&d_atan2>},
    {"atan2f", wrap<&f_atan2>}, {"ceilf", wrap<&f_ceil>}, {"cos", wrap<&d_cos>}, {"cosf", wrap<&f_cos>},
    {"exp", wrap<&d_exp>}, {"expf", wrap<&f_exp>}, {"floor", wrap<&d_floor>}, {"floorf", wrap<&f_floor>},
    {"fmod", wrap<&d_fmod>}, {"fmodf", wrap<&f_fmod>}, {"log", wrap<&d_log>}, {"log10", wrap<&d_log10>},
    {"logf", wrap<&f_log>}, {"pow", wrap<&d_pow>}, {"powf", wrap<&f_pow>}, {"round", wrap<&d_round>},
    {"sin", wrap<&d_sin>}, {"sinf", wrap<&f_sin>}, {"sqrt", wrap<&d_sqrt>}, {"sqrtf", wrap<&f_sqrt>},
    {"tanf", wrap<&f_tan>},
});

}  // namespace
}  // namespace phx
