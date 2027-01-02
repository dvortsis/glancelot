# SIDECARS: what a delete, a move, a copy and a rename take along when nothing else is chosen, in the shipped Main.qml with a real journal and a fake
# trash. Needs the source list and the helper of OperationJournalTests.cmake.
if(BUILD_TESTING)
  glancelot_journal_ui_test(sidecar_default_ui ${GLANCELOT_JOURNAL_SOURCES})
endif()
