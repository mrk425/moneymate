cmake_minimum_required(VERSION 3.25)
project(moneymate_backend VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Drogon CONFIG REQUIRED)
find_package(jwt-cpp CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)

add_library(openwall_bcrypt STATIC
    third_party/openwall_bcrypt/crypt_blowfish.c
    third_party/openwall_bcrypt/crypt_gensalt.c
    third_party/openwall_bcrypt/wrapper.c
)
target_include_directories(openwall_bcrypt PUBLIC third_party/openwall_bcrypt)
target_compile_definitions(openwall_bcrypt PRIVATE __SKIP_GNU)

file(GLOB ORM_MODELS CONFIGURE_DEPENDS models/*.cc)
add_library(moneymate_core OBJECT
    src/Config.cc
    src/Database.cc
    src/Errors.cc
    src/Validation.cc
    src/Password.cc
    src/Token.cc
    src/UserRepository.cc
    src/EmailVerifier.cc
    src/AuthService.cc
    src/ProfileService.cc
    src/GroupAuthorizationService.cc
    src/GroupRepository.cc
    src/GroupService.cc
    src/ExpenseRepository.cc
    src/ExpenseService.cc
    src/PersonalExpenseRepository.cc
    src/PersonalExpenseService.cc
    src/RecurringExpenseRepository.cc
    src/RecurringExpenseService.cc
    src/SavingsGoalRepository.cc
    src/SavingsGoalService.cc
    src/GoalAlertService.cc
    src/GoalContributionRepository.cc
    src/GoalContributionService.cc
    src/BudgetRepository.cc
    src/BudgetService.cc
    src/BudgetPeriod.cc
    src/NotificationRepository.cc
    src/NotificationService.cc
    src/BudgetAlertService.cc
    src/UserPreferences.cc
    src/ScheduledNotificationService.cc
    src/CategoryService.cc
    src/TransactionImportService.cc
    src/ReportService.cc
    src/MonthEndReportService.cc
    src/SpendingService.cc
    src/SettlementRepository.cc
    src/BalanceService.cc
    src/DashboardService.cc
    src/SettlementService.cc
    src/ReceiptStorageService.cc
    src/OcrWorker.cc
    src/ReceiptParser.cc
    src/AuthFilter.cc
    src/AuthController.cc
    src/ProfileController.cc
    src/GroupController.cc
    src/ExpenseController.cc
    src/PersonalExpenseController.cc
    src/CategoryController.cc
    src/RecurringExpenseController.cc
    src/SavingsGoalController.cc
    src/GoalContributionController.cc
    src/BudgetController.cc
    src/NotificationController.cc
    src/ReportController.cc
    src/MonthEndReportController.cc
    src/SpendingController.cc
    src/BalanceController.cc
    src/DashboardController.cc
    src/SettlementController.cc
    src/ReceiptController.cc
    src/ReceiptScanController.cc
    src/HealthController.cc
    ${ORM_MODELS}
)
target_include_directories(moneymate_core PUBLIC include models)
target_link_libraries(moneymate_core PUBLIC
    Drogon::Drogon
    jwt-cpp::jwt-cpp
    OpenSSL::Crypto
    unofficial::sqlite3::sqlite3
    openwall_bcrypt
)

add_executable(moneymate_server src/main.cc)
target_link_libraries(moneymate_server PRIVATE moneymate_core)
file(COPY database/migrations DESTINATION ${CMAKE_CURRENT_BINARY_DIR})

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(foundation_unit tests/foundation_test.cc)
    target_link_libraries(foundation_unit PRIVATE moneymate_core)
    add_executable(groups_unit tests/groups_test.cc)
    target_link_libraries(groups_unit PRIVATE moneymate_core)
    add_executable(group_leave_rename_unit tests/group_leave_rename_test.cc)
    target_link_libraries(group_leave_rename_unit PRIVATE moneymate_core)
    add_executable(expenses_unit tests/expenses_test.cc)
    target_link_libraries(expenses_unit PRIVATE moneymate_core)
    add_executable(balances_unit tests/balances_test.cc)
    target_link_libraries(balances_unit PRIVATE moneymate_core)
    add_executable(suggested_settlements_unit tests/suggested_settlements_test.cc)
    target_link_libraries(suggested_settlements_unit PRIVATE moneymate_core)
    add_executable(receipts_unit tests/receipts_test.cc)
    target_link_libraries(receipts_unit PRIVATE moneymate_core)
    add_executable(dashboard_unit tests/dashboard_test.cc)
    target_link_libraries(dashboard_unit PRIVATE moneymate_core)
    add_executable(personal_expenses_unit tests/personal_expenses_test.cc)
    target_link_libraries(personal_expenses_unit PRIVATE moneymate_core)
    add_executable(month_end_report_unit tests/month_end_report_test.cc)
    target_link_libraries(month_end_report_unit PRIVATE moneymate_core)
    add_executable(recurring_expenses_unit tests/recurring_expenses_test.cc)
    target_link_libraries(recurring_expenses_unit PRIVATE moneymate_core)
    add_executable(budgets_unit tests/budgets_test.cc)
    target_link_libraries(budgets_unit PRIVATE moneymate_core)
    add_executable(notifications_unit tests/notifications_test.cc)
    target_link_libraries(notifications_unit PRIVATE moneymate_core)
    add_executable(budget_alerts_unit tests/budget_alerts_test.cc)
    target_link_libraries(budget_alerts_unit PRIVATE moneymate_core)
    add_executable(scheduled_notifications_unit tests/scheduled_notifications_test.cc)
    target_link_libraries(scheduled_notifications_unit PRIVATE moneymate_core)
    add_executable(budget_month_unit tests/budget_month_test.cc)
    target_link_libraries(budget_month_unit PRIVATE moneymate_core)
    add_executable(categories_import_unit tests/categories_import_test.cc)
    target_link_libraries(categories_import_unit PRIVATE moneymate_core)
    add_executable(reports_unit tests/reports_test.cc)
    target_link_libraries(reports_unit PRIVATE moneymate_core)
    add_executable(spending_by_category_unit tests/spending_by_category_test.cc)
    target_link_libraries(spending_by_category_unit PRIVATE moneymate_core)
    add_executable(savings_goals_unit tests/savings_goals_test.cc)
    target_link_libraries(savings_goals_unit PRIVATE moneymate_core)
    add_executable(goal_contributions_unit tests/goal_contributions_test.cc)
    target_link_libraries(goal_contributions_unit PRIVATE moneymate_core)
    add_executable(receipt_parser_unit tests/receipt_parser_test.cc)
    target_link_libraries(receipt_parser_unit PRIVATE moneymate_core)
    # Manual check only (needs the PaddleOCR venv + models), so it has no add_test:
    #   ocr_worker_manual <paddle_ocr_dir> <image>
    add_executable(ocr_worker_manual tests/ocr_worker_manual.cc)
    target_link_libraries(ocr_worker_manual PRIVATE moneymate_core)
    add_test(NAME foundation_unit
        COMMAND foundation_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME groups_unit
        COMMAND groups_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME group_leave_rename_unit
        COMMAND group_leave_rename_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME expenses_unit
        COMMAND expenses_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME balances_unit
        COMMAND balances_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME suggested_settlements_unit
        COMMAND suggested_settlements_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME receipts_unit
        COMMAND receipts_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME dashboard_unit
        COMMAND dashboard_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME personal_expenses_unit
        COMMAND personal_expenses_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME month_end_report_unit
        COMMAND month_end_report_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME recurring_expenses_unit
        COMMAND recurring_expenses_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME budgets_unit
        COMMAND budgets_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME notifications_unit
        COMMAND notifications_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME budget_alerts_unit
        COMMAND budget_alerts_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME scheduled_notifications_unit
        COMMAND scheduled_notifications_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME budget_month_unit
        COMMAND budget_month_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME categories_import_unit
        COMMAND categories_import_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME reports_unit
        COMMAND reports_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME spending_by_category_unit
        COMMAND spending_by_category_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME savings_goals_unit
        COMMAND savings_goals_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME goal_contributions_unit
        COMMAND goal_contributions_unit ${CMAKE_CURRENT_BINARY_DIR}/migrations)
    add_test(NAME receipt_parser_unit COMMAND receipt_parser_unit)
    add_test(NAME receipt_scan_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/receipt_scan_integration.py
            $<TARGET_FILE:moneymate_server> ${CMAKE_CURRENT_SOURCE_DIR}/paddle_ocr)
    add_test(NAME backend_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME email_verification_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/email_verification_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME groups_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/groups_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME group_leave_rename_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/group_leave_rename_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME expenses_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/expenses_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME balances_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/balances_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME suggested_settlements_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/suggested_settlements_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME receipts_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/receipts_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME settlement_proof_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/settlement_proof_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME shared_expenses_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/shared_expenses_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME categories_import_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/categories_import_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME dashboard_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/dashboard_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME personal_expenses_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/personal_expenses_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME month_end_report_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/month_end_report_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME recurring_expenses_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/recurring_expenses_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME recurring_posting_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/recurring_posting_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME budgets_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/budgets_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME notifications_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/notifications_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME reports_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/reports_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME spending_by_category_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/spending_by_category_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME group_share_spending_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/group_share_spending_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME savings_goals_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/savings_goals_integration.py
            $<TARGET_FILE:moneymate_server>)
    add_test(NAME goal_contributions_integration
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/goal_contributions_integration.py
            $<TARGET_FILE:moneymate_server>)
endif()
