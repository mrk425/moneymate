# Budget threshold alerts

Budget alerts are evaluated for the current UTC month or Monday–Sunday UTC week. Category alerts
count explicitly linked expenses, new group shares, and recurring occurrences in the category. Overall alerts compare all of the user's
spending, including group shares, recurring occurrences, historical settlement entries, and unlinked expenses, against the sum of all category limits
for budgets of the same frequency. The user's `budget_alerts` preference must be enabled
(missing means enabled).

- Spending from 80% through 99.99% creates one `budget_80_percent` notification.
- A direct jump to 100% creates only `budget_100_percent`.
- If 80% was sent earlier, reaching 100% later creates the 100% notification too.

Category deduplication uses user, budget, category, period, and threshold. Overall deduplication
uses user, frequency, period, and threshold, so several named budgets produce one overall alert
per frequency. Reading an alert never allows it to be recreated, and later edits do not remove
historical alerts. Expense, recurring posting, budget-link, and budget-limit mutations evaluate alerts
in the same database transaction. Historical expense edits do not create current-period alerts.
