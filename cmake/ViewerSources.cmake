# EN-05: the viewer controller and the sources it needs in every executable that
# compiles it. The app target and each controller test consume this one list, so a
# new controller dependency is added here and nowhere else.
include_guard(GLOBAL)
set(GLANCELOT_VIEWER_SOURCES
  src/app/viewer_controller.cpp include/glancelot/viewer_controller.hpp
  src/app/decode_cache.cpp src/app/decode_cache.hpp
  # EN-12: the decoder worker session shared by the decode and prefetch paths.
  src/app/decode_client.cpp src/app/decode_client.hpp
  # E4: what the view offers when something can't be opened, and questions to a drive away from the GUI thread.
  src/app/recovery_ux.cpp src/app/recovery_ux.hpp src/app/drive_look.hpp src/app/folder_history_wiring.hpp src/app/folder_history_press.hpp
  # C3: photos side by side.
  src/app/compare_controller.cpp src/app/compare_controller.hpp
  src/app/compare_follow.cpp src/app/compare_follow.hpp
  src/app/compare_session.cpp include/glancelot/compare_panes.hpp
  src/app/compare_surface.cpp src/app/compare_surface.hpp
  src/app/settings_file.cpp include/glancelot/settings_file.hpp
  # B9 (F057): the tabs that a crash left open.
  src/app/restore_offer.cpp src/app/restore_offer.hpp)
# EN-04: the context services src/app/viewer_context.hpp installs beyond the controller.
# Every target that loads the shipped ui/Main.qml through that helper compiles this list
# (input_ui, pathbar_ui, grid_ui, fs_watch_ui, monitor_customization_ui, command_routing).
# Headers are listed for AUTOMOC; favorites_model.cpp needs settings_file.cpp from the list above.
set(GLANCELOT_VIEWER_CONTEXT_SOURCES
  src/app/favorites_model.cpp include/glancelot/favorites_model.hpp
  src/app/folder_history.cpp include/glancelot/folder_history.hpp
  src/app/gps_map_handoff.cpp src/app/gps_map_handoff.hpp)
# D2: the capability model and what fills it. Only the app and the capability tests compile it: it starts a decoder process and needs
# Qt Quick, Qt6::GuiPrivate and src/render. The viewer controller's sources come from the first list.
set(GLANCELOT_CAPABILITY_SOURCES
  src/app/capability_model.cpp include/glancelot/capability_model.hpp
  src/app/capability_probes.cpp src/app/capability_probes.hpp
  src/app/capability_service.cpp src/app/capability_service.hpp)
# B2-SLIM: the operation journal. A target that compiles this list also needs src/app/file_operation_service.cpp, for
# platform_trash::make(). The services reach the journal through src/app/mutation_journal.hpp, so they compile without this list. The
# app target lists it from B2-SLIM-B3 on, which installs the journal.
set(GLANCELOT_JOURNAL_SOURCES
  src/app/operation_journal.cpp include/glancelot/operation_journal.hpp
  src/app/operation_journal_format.cpp src/app/operation_journal_internal.hpp
  src/app/operation_journal_reconcile.cpp
  src/app/mutation_journal.cpp src/app/mutation_journal.hpp)
