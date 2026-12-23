#ifndef FOS_WEATHER_TEST_H
#define FOS_WEATHER_TEST_H

/* Answers of the weather services, whole and broken. Included by main.c. */

#define WEATHER_CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FOS_CORE_TEST check failed at weather_test.h:%d\n", __LINE__); failed = true; } } while (0)

static bool weather_test(void) {
    bool failed = false;
    WeatherReport report = {0};
    WeatherPlace places[2], place;
    Icon icon;
    const char *whole = "{\"current_units\":{\"temperature_2m\":\"C\"},\"current\":{\"time\":\"x\",\"temperature_2m\":-0.6,\"weather_code\":3,\"is_day\":0},"
                        "\"daily\":{\"time\":[\"a\",\"b\"],\"weather_code\":[3,80],\"temperature_2m_max\":[9.0,10.5],\"temperature_2m_min\":[-0.8,1.4]}}";
    WEATHER_CHECK(weather_read(whole, &report) && report.now == -0.6 && report.code == 3 && !report.day && report.high[1] == 10.5 && report.low[0] == -0.8 && report.codes[1] == 80);
    WEATHER_CHECK(!weather_read("{\"current\":{\"temperature_2m\":null,\"weather_code\":3,\"is_day\":0}}", &report) && !weather_read("{\"error\":true}", &report));
    WEATHER_CHECK(!weather_read("<html>", &report) && !weather_read(NULL, &report) && !weather_read("{\"current\":{\"temperature_2m\":5,\"weather_code\":1,\"is_day\":1},"
                  "\"daily\":{\"weather_code\":[1],\"temperature_2m_max\":[1],\"temperature_2m_min\":[1]}}", &report));
    WEATHER_CHECK(weather_places("{\"results\":[{\"name\":\"\"},{\"name\":\"Ankara\",\"latitude\":39.9,\"longitude\":32.8,\"admin1\":\"Ankara\",\"country\":\"T\"},"
                  "{\"name\":\"B\",\"latitude\":99,\"longitude\":1},{\"name\":\"C\",\"latitude\":-1,\"longitude\":-2,\"admin1\":\"D\"}]}", places, 2) == 2 &&
                  strcmp(places[0].region, "T") == 0 && strcmp(places[1].region, "D") == 0);
    WEATHER_CHECK(weather_places("{\"generationtime_ms\":0.1}", places, 2) == 0 && weather_places("{\"error\":true}", places, 2) == -1 && weather_places("no", places, 2) == -1);
    WEATHER_CHECK(weather_place_read("39.92 -32.85 Yeni Mahalle", &place) && place.longitude == -32.85 && strcmp(place.name, "Yeni Mahalle") == 0);
    WEATHER_CHECK(!weather_place_read("39.92 32.85", &place) && !weather_place_read("nan 1 A", &place) && !weather_place_read("99 1 A", &place) && !weather_place_read("", &place));
    char query[12];
    weather_query("İzmir a&b", query, sizeof(query));
    WEATHER_CHECK(strncmp(query, "%C4%B0zm", 8) == 0 && strlen(query) < sizeof(query));
    for (int code = 0; code < 100; ++code) for (int day = 0; day < 2; ++day) WEATHER_CHECK(strcmp(T(weather_words(code, day, &icon)), "") != 0);
    WEATHER_CHECK(strcmp(weather_words(0, false, &icon), "Bulutsuz") == 0 && icon == ICON_MOON);
    return failed;
}

#endif
