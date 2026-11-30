#ifndef CALCULATOR_CATALOG_H
#define CALCULATOR_CATALOG_H

/* Flash-only menu data; function arguments use the engine's documented order. */
typedef struct { const char *label; const char *text; } calculator_catalog_entry_t;
static const calculator_catalog_entry_t calculator_function_catalog[] = {
    {"sin", "sin("}, {"cos", "cos("}, {"tan", "tan("},
    {"asin", "asin("}, {"acos", "acos("}, {"atan", "atan("},
    {"sinh", "sinh("}, {"cosh", "cosh("}, {"tanh", "tanh("},
    {"asinh", "asinh("}, {"acosh", "acosh("}, {"atanh", "atanh("},
    {"sqrt", "sqrt("}, {"cbrt", "cbrt("}, {"root(n,x)", "root("},
    {"log(base,x)", "logbase("}, {"log10", "log("}, {"ln", "ln("},
    {"exp", "exp("}, {"Abs", "Abs("}, {"GCD", "GCD("}, {"LCM", "LCM("},
    {"Int", "Int("}, {"Intg", "Intg("}, {"Frac", "Frac("},
    {"求余数", "R"}, {"nPr", "nPr"}, {"nCr", "nCr"},
    {"factorial", "fact("}, {"Ran#", "Ran#"}, {"RanInt(a,b)", "RanInt("},
    {"Rnd", "Rnd("}, {"Pol(x,y)", "Pol("}, {"Rec(r,theta)", "Rec("},
    {"Integral(f,a,b)", "int("}, {"Derivative(f,a)", "d/dx("},
    {"Sum(f,a,b)", "sum("}, {"Product(f,a,b)", "prod("},
    {"conj", "conj("}, {"arg", "arg("}, {"Re", "Re("}, {"Im", "Im("},
    {"Degrees", "deg("}, {"Radians", "rad("}, {"Gradians", "grad("},
    {"Mixed fraction", "mix("}, {"DMS(d,m,s)", "dms("}, {"mod(a,b)", "mod("},
    {"化简 (Simp)", "Simp"}, {"百分号 (%)", "%"}
};
static const char *const calculator_constant_labels[] = {
    "h  Planck", "hbar", "c  speed of light", "epsilon0", "mu0", "Z0",
    "G  gravitation", "lP  Planck length", "tP  Planck time",
    "muN  nuclear magneton", "muB  Bohr magneton", "e  charge", "Phi0", "G0", "KJ", "RK",
    "mp  proton mass", "mn  neutron mass", "me  electron mass", "m_mu  muon mass",
    "a0  Bohr radius", "alpha", "re  electron radius", "lambdaC", "gamma_p",
    "lambdaCp", "lambdaCn", "Rinf", "mu_p", "mu_e", "mu_n", "mu_mu", "m_tau",
    "mu  atomic mass", "F  Faraday", "NA  Avogadro", "k  Boltzmann", "Vm  molar volume",
    "R  gas constant", "c1  radiation", "c2  radiation", "sigma  Stefan",
    "gn  gravity", "atm", "RK-90", "KJ-90", "t  Celsius offset"
};
static const char *const calculator_conversion_labels[] = {
    "in -> cm", "cm -> in", "ft -> m", "m -> ft", "yd -> m", "m -> yd",
    "mile -> km", "km -> mile", "n mile -> m", "m -> n mile", "pc -> km", "km -> pc",
    "acre -> m^2", "m^2 -> acre", "gal(US) -> L", "L -> gal(US)",
    "gal(UK) -> L", "L -> gal(UK)", "oz -> g", "g -> oz", "lb -> kg", "kg -> lb",
    "km/h -> m/s", "m/s -> km/h", "atm -> Pa", "Pa -> atm", "mmHg -> Pa", "Pa -> mmHg",
    "kgf/cm^2 -> Pa", "Pa -> kgf/cm^2", "psi -> kPa", "kPa -> psi",
    "kgf*m -> J", "J -> kgf*m", "J -> cal15", "cal15 -> J",
    "hp -> kW", "kW -> hp", "Fahrenheit -> Celsius", "Celsius -> Fahrenheit"
};
static const char *const calculator_format_labels[] = {
    "标准", "小数", "假分数", "带分数", "六十进制",
    "质因数分解", "代数形式(a+bi)", "极坐标形式", "工程记数法"
};
#endif
