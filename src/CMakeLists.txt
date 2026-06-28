add_executable(pomterm main.cpp)
target_link_libraries(pomterm
    PRIVATE
    ftxui::screen
    ftxui::dom
    ftxui::component
)
