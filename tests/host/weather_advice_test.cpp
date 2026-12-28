#include "weather_advice.h"

#include <iostream>
#include <string>

using weather_advice::ClothingAdvice;
using weather_advice::ClothingInput;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool condition, const char* name) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

ClothingInput Input(int low, int high, int wind = 0,
                    const char* text = "晴") {
    ClothingInput input;
    input.has_temperature_range = true;
    input.temp_min = low;
    input.temp_max = high;
    input.wind_scale = wind;
    input.weather_text = text;
    return input;
}

}  // namespace

int main() {
    int value = 0;
    Expect(weather_advice::ParseTemperature("-1", &value) && value == -1,
           "negative daily temperatures parse");
    Expect(weather_advice::ParseTemperature("31", &value) && value == 31,
           "positive daily temperatures parse");
    Expect(!weather_advice::ParseTemperature("4°C", &value) &&
               !weather_advice::ParseTemperature("", &value),
           "non-numeric or empty temperatures are rejected");
    Expect(weather_advice::MaxWindScale("1-3") == 3 &&
               weather_advice::MaxWindScale("6-7") == 7 &&
               weather_advice::MaxWindScale("微风") == 0,
           "wind-scale ranges use their strongest value");

    Expect(!ClothingInput{}.has_temperature_range &&
               ClothingAdvice(ClothingInput{}).empty(),
           "without a temperature range there is no clothing guess");
    Expect(ClothingAdvice(Input(-5, 0)) == "厚羽绒服、帽子手套",
           "freezing weather recommends the warmest layers");
    Expect(ClothingAdvice(Input(0, 5)) == "羽绒服或厚棉服",
           "near-freezing weather recommends a heavy coat");
    Expect(ClothingAdvice(Input(4, 10)) == "厚外套内搭毛衣",
           "cold weather recommends a thick outer layer");
    Expect(ClothingAdvice(Input(7, 15)) == "夹克或薄羽绒",
           "cool weather recommends a light padded or casual coat");
    Expect(ClothingAdvice(Input(10, 20)) ==
               "长袖衬衫或卫衣，早晚加件外套",
           "mild weather recommends long sleeves and a layer for a 10-degree swing");
    Expect(ClothingAdvice(Input(18, 25)) == "长袖衬衫或薄上衣",
           "warm weather recommends a light top");
    Expect(ClothingAdvice(Input(22, 30)) == "短袖或薄款衣裤",
           "hot weather recommends short sleeves");
    Expect(ClothingAdvice(Input(28, 35)) == "轻薄透气短袖",
           "very hot weather recommends breathable short sleeves");
    Expect(ClothingAdvice(Input(4, 15)) == "夹克或薄羽绒，早晚加件外套",
           "a large temperature swing adds a morning/evening layer");
    Expect(ClothingAdvice(Input(14, 18)) == "长袖衬衫或卫衣",
           "a small temperature swing does not add a layer");
    Expect(ClothingAdvice(Input(8, 15, 6)) ==
               "夹克或薄羽绒，注意防风",
           "strong wind adds a windproof reminder");
    Expect(ClothingAdvice(Input(0, 4, 0, "中雪")) ==
               "羽绒服或厚棉服，注意防滑",
           "snow adds a slip-prevention reminder");
    Expect(ClothingAdvice(Input(20, 26, 0, "小雨")) ==
               "短袖或薄款衣裤",
           "rain does not replace the temperature-based outfit advice");

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
