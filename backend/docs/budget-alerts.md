# Budget threshold alerts

Budget alerts are evaluated only for the current UTC month and only for expenses explicitly linked
to a budget. The user's `budget_alerts` preference must be enabled (missing means enabled).

- Spending from 80% through 99.99% creates one `budget_80_percent` notification.
- A direct jump to 100% creates only `budget_100_percent`.
- If 80% was sent earlier, reaching 100% later creates the 100% notification too.

The deduplication key includes user, budget, category, month, and threshold. Reading an alert never
allows it to be recreated, and later edits do not remove historical alerts. Expense, settlement,
budget-link, and budget-limit mutations evaluate alerts in the same database transaction.
