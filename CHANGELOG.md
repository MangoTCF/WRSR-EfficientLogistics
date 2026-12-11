# Changelog · Список изменений

## 1.3.1 · Mixed cargo fixes / Исправления смешанных грузов

- Mixed distribution and construction trips can now combine both multiple compatible resources and multiple destinations needing the same resource on one run, splitting in-transit reservations per stop.
- Distribution mixed dispatch now refreshes every added job so other-source jobs targeting earlier destinations update in the same tick.
- Fixed pickup transfer phase completion when finishing without a final native transfer call, reserved `load_margin_t` upfront on mixed construction loads, cleared leftover cargo on mixed construction return legs when `clear_rest = 1`, fixed unsafe `%s` resource logging in `UnloadConstruction`, and stopped freeing `AllocNear` memory on hook failure.
- Смешанные рейсы распределительных и строительных контор теперь могут объединять и разные совместимые грузы, и несколько адресов с одним и тем же ресурсом за один рейс, корректно распределяя резерв в пути по остановкам.
- Смешанная отправка в распределительных офисах теперь обновляет все добавленные задания, а не только последнее.
- Исправлено завершение фазы погрузки при пропуске последней записи, учёт `load_margin_t` на смешанных строительных рейсах, сброс остатка груза при возврате со стройки (`clear_rest = 1`), логирование ресурса в `UnloadConstruction` и освобождение памяти `AllocNear` при ошибке установки хуков.

## 1.3.0 · Mixed construction deliveries / Смешанные грузы для строек

- Road construction offices can combine compatible materials on a covered or open-hull truck when both materials share a configured pickup. The game accounts for each material separately at its assigned worksite.
- Автомобильные строительные конторы могут везти совместимые материалы одним крытым или бортовым грузовиком, если контора забирает их в одном месте. Игра учитывает каждый материал отдельно на назначенной стройке.

## 1.2.0 · Mixed cargo / Смешанные грузы

- Road distribution offices can send covered and open-hull trucks with several compatible resources on board. A truck uses spare space to pick up goods at one stop and can deliver them to one or more destinations.
- The planner accounts for each resource's share of truck capacity and reserves it separately at the destination. Mixed routes keep their cargo plan and loading progress when a save is reloaded.
- Mixed cargo is enabled by default. Set `mixed_cargo = 0` to dispatch new trips with a single resource at a time.
- Verified on Steam x64 1.2.0.9 with TesmioLoader 0.4.6. After reloading a save, one truck collected food, clothes and electronics from customs, delivered all three to a warehouse and returned empty.

### По-русски

- Автомобильные распределительные офисы могут отправлять крытые и бортовые грузовики с несколькими совместимыми видами груза. Грузовик забирает товары в одном месте и развозит их по одному или нескольким адресам.
- Место в кузове и объём поставки рассчитываются отдельно для каждого ресурса. План рейса и ход погрузки восстанавливаются при загрузке сохранения.
- Смешанные грузы включены по умолчанию. Чтобы новые рейсы перевозили по одному ресурсу, установите `mixed_cargo = 0`.
- Проверено на Steam x64 1.2.0.9 с TesmioLoader 0.4.6. После загрузки сохранения грузовик забрал на таможне продукты, одежду и электронику, доставил всё на склад и вернулся пустым.

## 1.1.0 · TesmioLoader port / Порт для TesmioLoader

- Ported Fantic's Efficient Logistics to Steam x64 1.2.0.9 and TesmioLoader 0.4.6.
- Перенесён мод Efficient Logistics от Fantic на Steam x64 1.2.0.9 и TesmioLoader 0.4.6.
