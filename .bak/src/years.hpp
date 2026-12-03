#pragma once
// generado por years.py (aproximado)
static bool yearRange(int year, int& from, int& to) {
    static const int starts[] = {128, 130636, 3938344, 15436032, 27788815, 40559951, 51591801, 58976325, 66144302, 77026264, 87321751, 98379545, 113708334, 130538926, 2000000000};
    if (year < 2013 || year > 2026) return false;
    from = starts[year - 2013];
    to = starts[year - 2012];
    return true;
}
