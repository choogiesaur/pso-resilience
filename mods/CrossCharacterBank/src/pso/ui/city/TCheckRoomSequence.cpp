#include "pso/system/memory.h"
#include "pso/system/CharacterSaveRecordLookup.h"
#include "pso/ui/window/MesetaWindowCreate.h"
#include "types.h"
#include "pso/ui/window/TWindowDeposit.h"
#include "pso/ui/window/TWindowMeseta.h"
#include "pso/ui/window/TWindowBase.h"
#include "pso/ui/city/TShopWindowBase.h"
#include "pso/system/task/TObject.h"
#include "pso/system/task/TMainTask.h"
#include "pso/boss/darkfalz/TOBoss4Rock.h"

#include "pso/ui/city/TShopSequence.h"
#include "pso/ui/city/TCheckRoomSequence.h"
#include "pso/ui/city/TShopKeepItemWindow.h"
#include "pso/ui/city/TShopGetItemWindow.h"
#include "pso/ui/city/TShopDeleteItemWindow.h"
#include "pso/ui/window/TWindowAddition.h"
#include "pso/ui/window/TWindowMenu.h"
#include "pso/ui/window/WindowLayout.h"
#include "pso/ui/frontend/TAdSinglePlyChrSelectGC.h"
#include "pso/ui/frontend/TAdPlayerLoadGC_MemCard.h"
#include "pso/network/TLobby.h"
#include "pso/system/GameModeQueries.h"
#include "pso/ui/CounterTextLookup.h"
#include "pso/ui/hud/TRaderMapCore.h"
#include "pso/ui/city/TShopEquipmentSellWindow.h"
#include "pso/ui/window/TWindowMainMenu.h"
#include "pso/ui/window/TWindowSubComCard.h"
#include "pso/ui/window/WindowMenuFactory.h"
#include "pso/player/TObjPlayer.h"
#include "pso/object/base/TObjAction.h"
#include "pso/system/ControllerInput.h"
#include "pso/ui/window/TWindowInputNumber.h"
#include "pso/item/TItemData.h"
#include "pso/item/shop/ShopItemSort.h"
#include <ginja/MemoryMove.h>
#include "pso/object/base/TObjBase.h"
#include "pso/ui/hud/SplitScreenQuery.h"
#include "pso/item/Meseta.h"
#include "ArrayCount.h"
#include "pso/item/ItemType.h"
#include <string.h>
#include "pso/system/save/CharacterFile.h"
#include "pso/system/ControllerInputState.h"
#include "pso/ui/frontend/CardLoadSequenceState.h"
#include "pso/system/GameModeQueries.h"

const char *check_room_sequence_name = "TCheckRoomSequence";
s32 lbl_805D6160;
s32 TCheckRoomSequence::error_return_text_id;
check_room_state_id TCheckRoomSequence::error_return_state;
TCheckRoomSequence *TCheckRoomSequence::active_instance;

typedef void (TCheckRoomSequence::*StateHandler)();

BankItemRecord *bank_item_records_by_slot[4];
s32 bank_item_count_by_slot[4];
s32 bank_meseta_by_slot[4];
u32 TCheckRoomSequence::slot_active_flags[4];

s32 add_to_bank_stack(TItemData *item, s32 amount, s32 slot);
s32 get_bank_meseta_capacity(s32 i);
s32 bank_credit_meseta(s32 v, s32 i);
s32 bank_debit_meseta(s32 v, s32 i);
void copy_bank_from_card_window(s32 slot);

// --- Offline cross-slot bank access ------------------------------------------
// The memory-card character slot whose bank is currently loaded into the
// working buffer (index get_split_screen_slot(), which is 0 in single screen).
// Equals the playing character's own slot for the stock flow.
static s32 check_room_card_slot;
// Set when a bank other than the player's own has been changed, so the whole
// character file is written back to the card before the Check Room closes.
static s32 check_room_other_slot_dirty;
// Set once close_window has kicked that card write, to wait for it to finish.
static s32 check_room_save_kicked;
// Shoulder buttons (L/R) accumulated while held at the Deposit/Take menu; the
// bank switch is committed on release so an L+R press reads as one combo.
static u32 check_room_shoulder_accum;

static const char *check_room_no_character_message = "There's no character saved in that slot.";
// Composed "<name>'s Check Room. May I help you?" for another slot's bank.
static char check_room_name_message[64];

// The playing character's own memory-card slot.
static s32 check_room_own_slot() {
    return TAdSinglePlyChrSelectGC::get_selection();
}

// A greeting that names the character whose bank card slot `card_slot` holds.
static const char *check_room_target_bank_message(s32 card_slot) {
    const char *raw;
    const char *name;
    char *dst;
    s32 maxlen;
    s32 i;
    u8 c;
    if (card_character_save_buffer == NULL) {
        return check_room_no_character_message;
    }
    raw = card_character_save_buffer->slots[card_slot].chardata.m_disp_part2.name;
    name = raw;
    // The name is a MARKED field: strip a leading tab + 'E' (Latin-1) or 'J'
    // (SJIS) language tag so only the text itself is shown.
    if ((u8)name[0] == 0x09 && ((u8)name[1] == 0x45 || (u8)name[1] == 0x4A)) {
        name += 2;
    }
    maxlen = (s32)sizeof(card_character_save_buffer->slots[card_slot].chardata.m_disp_part2.name) -
             (s32)(name - raw);
    dst = check_room_name_message;
    for (i = 0; i < maxlen; i++) {
        c = (u8)name[i];
        if (c == 0) {
            break;
        }
        // '<' and '>' drive the shop message parser, so keep a stray one that
        // happens to be in the name from being read as a tag.
        if (c == '<' || c == '>') {
            c = ' ';
        }
        *dst++ = (char)c;
    }
    strcpy(dst, "'s Check Room.\nMay I help you?");
    return check_room_name_message;
}

// The save record the working buffer should read from and write to while the
// Check Room is pointed at another character's bank. NULL selects the stock
// path (the playing character's own bank, via active_character_save_record).
static CharacterSaveRecord *check_room_target_record() {
    if (is_split_screen() || card_character_save_buffer == NULL) {
        return NULL;
    }
    if (check_room_card_slot == check_room_own_slot()) {
        return NULL;
    }
    return &card_character_save_buffer->slots[check_room_card_slot].record;
}

#pragma push
#pragma optimization_level 4

int TCheckRoomSequence::get_room_table_entry(int slot) {
    return bank_item_count_by_slot[slot];
}

int TCheckRoomSequence::get_room_data(int slot) {
    return bank_meseta_by_slot[slot];
}

void TWindowInputNumber::set_scale(f32 x, f32 y) {
    scaleX = x;
    scaleY = y;
}

int TWindowInputNumber::is_confirmed() {
    return (this->inputFlags & 0x2) != 0;
}

s32 TWindowInputNumber::get_value() {
    return this->value;
}

int TWindowInputNumber::is_cancelled() {
    return (this->inputFlags & 0x4) != 0;
}

#pragma pop

void TShopWindowBase::display_shop_message(s32 id, s32 flags) {}

BankItemRecord::BankItemRecord() {
    init();
}

void BankItemRecord::init() {
    item.init();
    amount = 0;
    used = 0;
}

s32 BankItemRecord::is_empty() {
    return (u8)(used == 0);
}

void TCheckRoomSequence::copy_item_to_bank_entry(BankItemRecord *entry, TItemData *item) {
    entry->item.data1.data_u8[0] = item->data1.data_u8[0];
    entry->item.data1.data_u8[1] = item->data1.data_u8[1];
    entry->item.data1.data_u8[2] = item->data1.data_u8[2];
    entry->item.data1.data_u8[3] = item->data1.data_u8[3];
    entry->item.data1.data_u8[4] = item->data1.data_u8[4];
    entry->item.data1.data_u8[5] = item->data1.data_u8[5];
    entry->item.data1.weapon.attributes[0].copy(&item->data1.weapon.attributes[0]);
    entry->item.data1.weapon.attributes[1].copy(&item->data1.weapon.attributes[1]);
    entry->item.data1.weapon.attributes[2].copy(&item->data1.weapon.attributes[2]);
    entry->item.id = item->id;
    entry->item.data2.data_u32 = item->data2.data_u32;
    entry->amount = 1;
    entry->used = 1;
}

void TCheckRoomSequence::copy_data(BankItemRecord *record, TItemData *dst) {
    dst->data1.data_u8[0] = record->item.data1.data_u8[0];
    dst->data1.data_u8[1] = record->item.data1.data_u8[1];
    dst->data1.data_u8[2] = record->item.data1.data_u8[2];
    dst->data1.data_u8[3] = record->item.data1.data_u8[3];
    dst->data1.data_u8[4] = record->item.data1.data_u8[4];
    dst->data1.data_u8[5] = record->item.data1.data_u8[5];
    dst->data1.weapon.attributes[0].copy(&record->item.data1.weapon.attributes[0]);
    dst->data1.weapon.attributes[1].copy(&record->item.data1.weapon.attributes[1]);
    dst->data1.weapon.attributes[2].copy(&record->item.data1.weapon.attributes[2]);
    dst->id = record->item.id;
    dst->data2.data_u32 = record->item.data2.data_u32;
}

void TCheckRoomSequence::init_item_entry(BankItemRecord *record) {
    record->item.init();
    record->amount = 0;
    record->used = 0;
}

void TCheckRoomSequence::alloc_item_buffers() {
    s32 i;
    s32 j;

    for (j = 0; j < ARRAY_COUNT(bank_meseta_by_slot); j++) {
        bank_meseta_by_slot[j] = 0;
        bank_item_count_by_slot[j] = 0;
        bank_item_records_by_slot[j] = NULL;
    }
    if (is_split_screen() == 1) {
        for (i = 0; i < ARRAY_COUNT(bank_item_records_by_slot); i++) {
            bank_item_records_by_slot[i] = new BankItemRecord[200];
        }
    } else {
        bank_item_records_by_slot[0] = new BankItemRecord[200];
    }
}

void TCheckRoomSequence::free_bank_item_records() {
    s32 i;
    for (i = ARRAY_COUNT(bank_item_records_by_slot) - 1; i >= 0; i--) {
        if (bank_item_records_by_slot[i] != NULL) {
            delete[] bank_item_records_by_slot[i];
            bank_item_records_by_slot[i] = NULL;
        }
        bank_meseta_by_slot[i] = 0;
        bank_item_count_by_slot[i] = 0;
    }
}

void copy_bank_from_card_window(s32 slot) {
    CharacterSaveRecord *w = check_room_target_record();
    if (w == NULL) {
        w = get_character_save_record(slot);
    }
    if (w != 0) {
        bank_meseta_by_slot[slot] = w->bank_meseta;
        bank_item_count_by_slot[slot] = w->bank_item_count;
        move_data(bank_item_records_by_slot[slot], w->bank_items, sizeof(w->bank_items));
    }
}

void copy_bank_to_card_window(s32 slot) {
    CharacterSaveRecord *other;
    CharacterSaveRecord *w;
    if (TAdSinglePlyChrSelectGC::is_ready()) {
        other = check_room_target_record();
        w = (other != NULL) ? other : get_character_save_record(slot);
        if (w != 0) {
            w->bank_meseta = bank_meseta_by_slot[slot];
            w->bank_item_count = bank_item_count_by_slot[slot];
            move_data(w->bank_items, bank_item_records_by_slot[slot], sizeof(w->bank_items));
            if (other != NULL) {
                check_room_other_slot_dirty = 1;
            }
        }
    }
}

s32 store_item_in_bank(TItemData *item, s32 amount, s32 slot) {
    BankItemRecord *recs = bank_item_records_by_slot[slot];
    s32 i;
    if (add_to_bank_stack(item, amount, slot) != 0) {
        return 1;
    }
    if (!bank_has_free_row(slot)) {
        return 0;
    }
    for (i = 0; i < 200; i++) {
        if (recs[i].is_empty()) {
            TCheckRoomSequence::copy_item_to_bank_entry(&recs[i], item);
            bank_item_count_by_slot[slot]++;
            copy_bank_to_card_window(slot);
            return 1;
        }
    }
    return 0;
}

s32 TCheckRoomSequence::copy_item_record(int idx, TItemData *data, int slot) {
    BankItemRecord *recs = bank_item_records_by_slot[slot];
    if (idx > 199) {
        return 0;
    }
    if (recs[idx].is_empty()) {
        return 0;
    }
    copy_data(&recs[idx], data);
    return 1;
}

s32 copy_bank_item_with_stack_limit(s32 idx, TItemData *data, s32 *out, s32 slot) {
    BankItemRecord *records = bank_item_records_by_slot[slot];
    s32 max;
    if (idx > 199) {
        return 0;
    }
    if (records[idx].is_empty()) {
        return 0;
    }
    TCheckRoomSequence::copy_data(&records[idx], data);
    *out = records[idx].amount;
    max = data->get_max_stack_size();
    if (max < *out) {
        *out = max;
        records[idx].amount = *out;
    }
    return 1;
}

void TCheckRoomSequence::remove_bank_item_amount(int idx, int amount, int slot) {
    BankItemRecord *recs = bank_item_records_by_slot[slot];
    s32 n;
    if (idx <= 199) {
        if (recs[idx].item.data1.data_u8[0] != ITEM_TYPE_TOOL) {
            init_item_entry(&recs[idx]);
            bank_item_count_by_slot[slot]--;
            copy_bank_to_card_window(slot);
        } else if (get_item_def(&recs[idx].item) == 0) {
            init_item_entry(&recs[idx]);
            bank_item_count_by_slot[slot]--;
            copy_bank_to_card_window(slot);
        } else if (!recs[idx].is_empty()) {
            n = recs[idx].amount;
            n -= amount;
            if (n >= 0) {
                if (n == 0) {
                    init_item_entry(&recs[idx]);
                    bank_item_count_by_slot[slot]--;
                    copy_bank_to_card_window(slot);
                } else {
                    recs[idx].amount = n;
                    copy_bank_to_card_window(slot);
                }
            }
        }
    }
}

s32 delete_bank_item(const TItemData *item, s32 slot) {
    BankItemRecord *rec = bank_item_records_by_slot[slot];
    s32 i;
    for (i = 0; i < 200; i++, rec++) {
        if (!rec->is_empty() && rec->item.data1.data_u8[0] == item->data1.data_u8[0] &&
            rec->item.data1.data_u8[1] == item->data1.data_u8[1] &&
            rec->item.data1.data_u8[2] == item->data1.data_u8[2] &&
            rec->item.data1.data_u8[3] == item->data1.data_u8[3] &&
            rec->item.data1.data_u8[4] == item->data1.data_u8[4] &&
            rec->item.data1.data_u8[5] == item->data1.data_u8[5]) {
            TCheckRoomSequence::init_item_entry(rec);
            copy_bank_to_card_window(slot);
            return 1;
        }
    }
    return 0;
}

s32 bank_credit_meseta(s32 v, s32 i) {
    bank_meseta_by_slot[i] += v;
    return 1;
}

s32 bank_debit_meseta(s32 v, s32 i) {
    if (bank_meseta_by_slot[i] < v) {
        return 0;
    }
    bank_meseta_by_slot[i] -= v;
    return 1;
}

s32 add_to_bank_stack(TItemData *item, s32 amount, s32 slot) {
    BankItemRecord *recs = bank_item_records_by_slot[slot];
    s32 i;
    if (item->data1.data_u8[0] != ITEM_TYPE_TOOL) {
        return 0;
    }
    if (get_item_def(item) == 0) {
        return 0;
    }
    for (i = 0; i < 200; i++) {
        if (!recs[i].is_empty() && item->data1.data_u8[0] == recs[i].item.data1.data_u8[0] &&
            item->data1.data_u8[1] == recs[i].item.data1.data_u8[1] &&
            item->data1.data_u8[2] == recs[i].item.data1.data_u8[2]) {
            recs[i].amount += amount;
            if (recs[i].amount > recs[i].item.get_max_stack_size()) {
                recs[i].amount = recs[i].item.get_max_stack_size();
            }
            return 1;
        }
    }
    for (i = 0; i < 200; i++) {
        if (recs[i].is_empty()) {
            TCheckRoomSequence::copy_item_to_bank_entry(&recs[i], item);
            recs[i].amount = amount;
            bank_item_count_by_slot[slot]++;
            return 1;
        }
    }
    return 0;
}

s32 get_bank_deposit_capacity_for_item(TItemData *item, s32 slot) {
    BankItemRecord *recs = bank_item_records_by_slot[slot];
    s32 i;
    if (item->data1.data_u8[0] != ITEM_TYPE_TOOL) {
        return 0;
    }
    if (get_item_def(item) == 0) {
        return 0;
    }
    for (i = 0; i < 200; i++) {
        if (!recs[i].is_empty() && item->data1.data_u8[0] == recs[i].item.data1.data_u8[0] &&
            item->data1.data_u8[1] == recs[i].item.data1.data_u8[1] &&
            item->data1.data_u8[2] == recs[i].item.data1.data_u8[2] &&
            item->data1.data_u8[4] == recs[i].item.data1.data_u8[4]) {
            return recs[i].item.get_max_stack_size() - recs[i].amount;
        }
    }
    if (bank_has_free_row(slot) == 0) {
        return 0;
    }
    return item->get_max_stack_size();
}

void sort_bank_items(s32 slot) {
    TCheckRoomSequence::compact_items(0);
    bank_item_records_by_slot[slot]->sort_records(bank_item_count_by_slot[slot], BANK_SORT_KEY_ITEM_CODE);
}

void TCheckRoomSequence::compact_items(int slot) {
    BankItemRecord *a;
    BankItemRecord *b;
    BankItemRecord *base = bank_item_records_by_slot[slot];
    for (a = base; a < base + 199; a++) {
        if (a->is_empty()) {
            for (b = a + 1; b < base + 200; b++) {
                if (!b->is_empty()) {
                    *a = *b;
                    init_item_entry(b);
                    break;
                }
            }
        }
    }
}

s32 get_bank_meseta_capacity(s32 i) {
    return MESETA_MAX - bank_meseta_by_slot[i];
}

s32 bank_has_free_row(s32 slot) {
    return bank_item_count_by_slot[slot] <= 199;
}

void TCheckRoomSequence::reset_slots() {
    lbl_805D6160 = 0;
    error_return_text_id = 0;
    error_return_state = CHECK_ROOM_RESTORE_PLAYER_STATE;
    active_instance = NULL;
    for (s32 i = 0; i < ARRAY_COUNT(slot_active_flags); i++) {
        slot_active_flags[i] = 0;
    }
}

void TCheckRoomSequence::reset_slot_state() {
    lbl_805D6160 = 0;
    error_return_text_id = 0;
    error_return_state = CHECK_ROOM_RESTORE_PLAYER_STATE;
    active_instance = NULL;
    for (s32 i = 0; i < ARRAY_COUNT(slot_active_flags); i++) {
        slot_active_flags[i] = 0;
    }
}

TCheckRoomSequence::TCheckRoomSequence(TObject *parent, TObjPlayer *player) : TShopSequence(parent) {
    m_name = check_room_sequence_name;
    this->player = player;
    number_input = NULL;
    meseta_window = NULL;
    choice_menu = NULL;
    deposit_window = NULL;
    extra_window = NULL;
    counter_camera = NULL;
    menu_step = CHECK_ROOM_MENU_STEP_BUILD;
    set_state(CHECK_ROOM_RESTORE_PLAYER_STATE);
    active_instance = this;
    scratch_buffer = NULL;
    slot_active_flags[get_split_screen_slot()] = 1;
}

TCheckRoomSequence::~TCheckRoomSequence() {
    if (counter_camera != NULL) {
        counter_camera->queue_destruction();
        counter_camera = NULL;
    }
    close_message_window();
    if (number_input != NULL) {
        number_input->close();
        number_input = NULL;
    }
    if (deposit_window != NULL) {
        deposit_window->close();
        deposit_window = NULL;
    }
    if (meseta_window != NULL) {
        meseta_window->close();
        meseta_window = NULL;
    }
    if (choice_menu != NULL) {
        choice_menu->close();
        choice_menu = NULL;
    }
    close_extra_window();
    slot_active_flags[get_split_screen_slot()] = 0;
    if (scratch_buffer != NULL) {
        safe_free(scratch_buffer);
        scratch_buffer = NULL;
    }
}

void TCheckRoomSequence::update_state() {
    static StateHandler fns[CHECK_ROOM_STATE_COUNT] = {
        (StateHandler)&TCheckRoomSequence::restore_player_state,
        (StateHandler)&TCheckRoomSequence::open_bank,
        (StateHandler)&TCheckRoomSequence::handle_root_choice,
        (StateHandler)&TCheckRoomSequence::handle_deposit_choice,
        (StateHandler)&TCheckRoomSequence::open_deposit_item_window,
        (StateHandler)&TCheckRoomSequence::accept_meseta_deposit,
        (StateHandler)&TCheckRoomSequence::begin_meseta_deposit,
        (StateHandler)&TCheckRoomSequence::begin_meseta_withdrawal,
        0,
        (StateHandler)&TCheckRoomSequence::open_get_item_window,
        (StateHandler)&TCheckRoomSequence::handle_withdraw_choice,
        (StateHandler)&TCheckRoomSequence::close_window,
        (StateHandler)&TCheckRoomSequence::accept_meseta_withdrawal,
        (StateHandler)&TCheckRoomSequence::close_window,
        (StateHandler)&TCheckRoomSequence::noop_state_14,
        (StateHandler)&TCheckRoomSequence::noop_state_15,
        (StateHandler)&TCheckRoomSequence::handle_error_ack,
        (StateHandler)&TCheckRoomSequence::wait_for_item_window,
        (StateHandler)&TCheckRoomSequence::handle_delete_chosen,
        (StateHandler)&TCheckRoomSequence::open_delete_item_window,
    };
    if (fns[state]) {
        (this->*fns[state])();
    }
}

void TCheckRoomSequence::restore_player_state() {
    TShopSequence::restore_player_state();
    check_room_card_slot = check_room_own_slot();
    check_room_other_slot_dirty = 0;
    check_room_save_kicked = 0;
    check_room_shoulder_accum = 0;
    copy_bank_from_card_window(get_split_screen_slot());
    set_state(CHECK_ROOM_OPEN_BANK);
}

void TCheckRoomSequence::open_bank() {
    NJS_POINT2 position;
    position.x = 332.0f;
    position.y = 80.0f;
    create_message_window(get_window_layout_position(44), &position);
    display_shop_message(SHOP_TEXT_CHECK_ROOM_WELCOME, 1);
    meseta_window = create_meseta_window(get_player_entity_id());
    deposit_window = new TWindowDeposit(get_player_entity_id());
    deposit_window->set_meseta(get_room_data(get_split_screen_slot()));
    menu_step = CHECK_ROOM_MENU_STEP_BUILD;
    counter_camera = set_service_counter_camera(this, 6);
    set_state(CHECK_ROOM_ROOT_CHOICE);
}

void TCheckRoomSequence::close_window() {
    if (!is_message_ready()) {
        return;
    }
    // Wait for a cross-slot card write we started to reach the card before the
    // sequence is torn down.
    if (get_card_load_sequence_state() != CARD_LOAD_SEQUENCE_IDLE) {
        return;
    }
    if (poll_memcard_result((s8)TAdSinglePlyChrSelectGC::get_chr_select_state()) != 0) {
        return;
    }
    if (!check_room_save_kicked) {
        if (!is_decide_pressed() && !is_cancel_pressed()) {
            return;
        }
        copy_bank_to_card_window(get_split_screen_slot());
        if (check_room_other_slot_dirty) {
            // Another character's bank was changed: persist the whole character
            // file (own slot plus the edited slots) to the memory card now.
            card_load_sequence_state = CARD_LOAD_SEQUENCE_PREPARE_SAVE_DATA;
            check_room_save_kicked = 1;
            return;
        }
    }
    close_if_single_screen();
    TShopSequence::close_window();
    queue_destruction();
}

void TCheckRoomSequence::noop_state_14() {}

void TCheckRoomSequence::noop_state_15() {}

void TCheckRoomSequence::handle_root_choice() {
    s32 selected_menu_value;
    s32 selected_value;
    if (check_room_ready()) {
        switch (menu_step) {
        case CHECK_ROOM_MENU_STEP_BUILD:
            if (choice_menu == NULL) {
                choice_menu = create_window_menu(get_window_layout_position(43), 2, player->get_entity_id());
                choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_DEPOSIT), 6, 0);
                choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_TAKE), 6, 1);
                choice_menu->calc_window_size();
                choice_menu->align_menu_entry_positions();
                choice_menu->set_ready_flag();
                choice_menu->set_position_xy(get_scale(), get_scale());
            }
            menu_step = CHECK_ROOM_MENU_STEP_WAIT;
            return;
        case CHECK_ROOM_MENU_STEP_WAIT:
            // A shoulder combo tapped here switches which character's bank is
            // active and shows that character's greeting, leaving the Deposit/
            // Take menu up so the next choice acts on the switched bank. Commit
            // on release, accumulating the held bits so L+R reads as one combo.
            {
                u32 shoulder = controller_input_state.controllers[player->get_controller_port()].buttons &
                               (BUTTON_L | BUTTON_R);
                if (shoulder != 0) {
                    check_room_shoulder_accum |= shoulder;
                } else if (check_room_shoulder_accum != 0) {
                    s32 target = read_target_slot_from_buttons(check_room_shoulder_accum);
                    check_room_shoulder_accum = 0;
                    // Tapping the active bank's own combo returns to the player's
                    // own bank.
                    if (target == check_room_card_slot) {
                        target = check_room_own_slot();
                    }
                    if (!switch_target_slot(target)) {
                        display_message(check_room_no_character_message, 1);
                    }
                }
            }
            if (choice_menu != NULL && choice_menu->is_decided()) {
                check_room_shoulder_accum = 0;
                selected_menu_value = choice_menu->get_selected_value();
                if (selected_menu_value == 0) {
                    set_state(CHECK_ROOM_DEPOSIT_CHOICE);
                    choice_menu->close();
                    choice_menu = NULL;
                }
                if (selected_menu_value == 1) {
                    set_state(CHECK_ROOM_WITHDRAW_CHOICE);
                    choice_menu->close();
                    choice_menu = NULL;
                }
                menu_step = CHECK_ROOM_MENU_STEP_BUILD;
            }
            if (choice_menu != NULL && choice_menu->is_cancelled()) {
                check_room_shoulder_accum = 0;
                display_shop_message(SHOP_TEXT_CHECK_ROOM_GOODBYE, 1);
                set_state(CHECK_ROOM_CLOSE);
                choice_menu->close();
                choice_menu = NULL;
                menu_step = CHECK_ROOM_MENU_STEP_BUILD;
                return;
            }
            break;
        }
    } else {
        switch (menu_step) {
        case CHECK_ROOM_MENU_STEP_BUILD:
            if (choice_menu == NULL) {
                choice_menu = create_window_menu(get_window_layout_position(43), 2, player->get_entity_id());
                choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_DELETE), 6, 1);
                choice_menu->calc_window_size();
                choice_menu->align_menu_entry_positions();
                choice_menu->set_ready_flag();
                choice_menu->set_position_xy(get_scale(), get_scale());
            }
            menu_step = CHECK_ROOM_MENU_STEP_WAIT;
            return;
        case CHECK_ROOM_MENU_STEP_WAIT:
            if (choice_menu != NULL && choice_menu->is_decided()) {
                selected_value = choice_menu->get_selected_value();
                if (selected_value == 0) {
                    set_state(CHECK_ROOM_WITHDRAW_CHOICE);
                    choice_menu->close();
                    choice_menu = NULL;
                }
                if (selected_value == 1) {
                    set_state(CHECK_ROOM_DELETE_CHOSEN);
                    choice_menu->close();
                    choice_menu = NULL;
                }
                menu_step = CHECK_ROOM_MENU_STEP_BUILD;
            }
            if (choice_menu != NULL && choice_menu->is_cancelled()) {
                display_shop_message(SHOP_TEXT_CHECK_ROOM_GOODBYE, 1);
                set_state(CHECK_ROOM_CLOSE);
                choice_menu->close();
                choice_menu = NULL;
                menu_step = CHECK_ROOM_MENU_STEP_BUILD;
            }
            return;
        }
    }
}

void TCheckRoomSequence::handle_deposit_choice() {
    s32 selected_menu_value;
    switch (menu_step) {
    case CHECK_ROOM_MENU_STEP_BUILD:
        if (choice_menu == NULL) {
            choice_menu = create_window_menu(get_window_layout_position(43), 2, player->get_entity_id());
            choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_MESETA), 6, 0);
            choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_ITEM), 6, 1);
            choice_menu->calc_window_size();
            choice_menu->align_menu_entry_positions();
            choice_menu->set_ready_flag();
            choice_menu->set_position_xy(get_scale(), get_scale());
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_WHAT_TO_DEPOSIT, 1);
        menu_step = CHECK_ROOM_MENU_STEP_WAIT;
        return;
    case CHECK_ROOM_MENU_STEP_WAIT:
        if (choice_menu != NULL && choice_menu->is_decided()) {
            selected_menu_value = choice_menu->get_selected_value();
            if (selected_menu_value == 0) {
                set_state(CHECK_ROOM_BEGIN_MESETA_DEPOSIT);
                choice_menu->close();
                choice_menu = NULL;
            }
            if (selected_menu_value == 1) {
                set_state(CHECK_ROOM_OPEN_DEPOSIT_ITEM_WINDOW);
                choice_menu->close();
                choice_menu = NULL;
            }
            menu_step = CHECK_ROOM_MENU_STEP_BUILD;
        }
        if (choice_menu != NULL && choice_menu->is_cancelled()) {
            display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
            set_state(CHECK_ROOM_ROOT_CHOICE);
            choice_menu->close();
            choice_menu = NULL;
            menu_step = CHECK_ROOM_MENU_STEP_BUILD;
        }
        return;
    }
}

void TCheckRoomSequence::handle_withdraw_choice() {
    s32 selected_menu_value;
    switch (menu_step) {
    case CHECK_ROOM_MENU_STEP_BUILD:
        if (choice_menu == NULL) {
            choice_menu = create_window_menu(get_window_layout_position(43), 2, player->get_entity_id());
            choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_MESETA), 6, 0);
            choice_menu->add_text_entry(get_shop_text(SHOP_TEXT_ITEM), 6, 1);
            choice_menu->calc_window_size();
            choice_menu->align_menu_entry_positions();
            choice_menu->set_ready_flag();
            choice_menu->set_position_xy(get_scale(), get_scale());
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_WHAT_TO_TAKE, 1);
        menu_step = CHECK_ROOM_MENU_STEP_WAIT;
        return;
    case CHECK_ROOM_MENU_STEP_WAIT:
        if (choice_menu != NULL && choice_menu->is_decided()) {
            selected_menu_value = choice_menu->get_selected_value();
            if (selected_menu_value == 0) {
                set_state(CHECK_ROOM_BEGIN_MESETA_WITHDRAWAL);
                choice_menu->close();
                choice_menu = NULL;
            }
            if (selected_menu_value == 1) {
                set_state(CHECK_ROOM_OPEN_GET_ITEM_WINDOW);
                choice_menu->close();
                choice_menu = NULL;
            }
            menu_step = CHECK_ROOM_MENU_STEP_BUILD;
        }
        if (choice_menu != NULL && choice_menu->is_cancelled()) {
            display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
            set_state(CHECK_ROOM_ROOT_CHOICE);
            choice_menu->close();
            choice_menu = NULL;
            menu_step = CHECK_ROOM_MENU_STEP_BUILD;
        }
        return;
    }
}

void TCheckRoomSequence::handle_delete_chosen() {
    set_state(CHECK_ROOM_OPEN_DELETE_ITEM_WINDOW);
}

void TCheckRoomSequence::open_deposit_item_window() {
    TShopKeepItemWindow *window;
    if (get_room_table_entry(get_split_screen_slot()) > 200) {
        display_shop_message(SHOP_TEXT_CHECK_ROOM_ITEM_STORAGE_FULL, 1);
        error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
        error_return_state = CHECK_ROOM_ROOT_CHOICE;
        set_state(CHECK_ROOM_ERROR_ACK);
        return;
    }
    display_shop_message(SHOP_TEXT_CHECK_ROOM_WHICH_ITEM, 1);
    window = new TShopKeepItemWindow(tl_05, this, player);
    window->ok_callback = finish_room_check;
    window->cancel_callback = init_check_params;
    reset_controller_input_state();
    set_state(CHECK_ROOM_ITEM_WINDOW_OPEN);
}

void TCheckRoomSequence::begin_meseta_deposit() {
    s32 slot = get_split_screen_slot();
    s32 meseta;
    s32 amount;
    if (get_bank_meseta_capacity(slot) > 0) {
        meseta = player->get_actor_meseta();
        if (meseta > 0) {
            amount = get_bank_meseta_capacity(slot);
            amount = (amount < meseta) ? amount : meseta;
            if (number_input == NULL) {
                number_input =
                    new TWindowInputNumber(get_window_layout_position(43), 1, amount, 1, get_player_entity_id());
                if (number_input != NULL && get_active_view_count() > 2) {
                    number_input->set_scale(0.75f, 0.75f);
                }
            }
            reset_controller_input_state();
            display_shop_message(SHOP_TEXT_CHECK_ROOM_MESETA_DEPOSIT_AMOUNT, 1);
            set_state(CHECK_ROOM_ACCEPT_MESETA_DEPOSIT);
            return;
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_NO_MESETA, 1);
        error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
        error_return_state = CHECK_ROOM_ROOT_CHOICE;
        set_state(CHECK_ROOM_ERROR_ACK);
        return;
    }
    display_shop_message(SHOP_TEXT_CHECK_ROOM_MESETA_BOX_FULL, 1);
    error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
    error_return_state = CHECK_ROOM_ROOT_CHOICE;
    set_state(CHECK_ROOM_ERROR_ACK);
}

void TCheckRoomSequence::accept_meseta_deposit() {
    s32 amount;
    s32 slot;
    if (number_input != NULL && number_input->is_confirmed()) {
        amount = number_input->get_value();
        slot = get_split_screen_slot();
        bank_credit_meseta(amount, slot);
        player->try_spend_actor_meseta(amount);
        copy_bank_to_card_window(slot);
        if (deposit_window != NULL) {
            deposit_window->set_meseta(get_room_data(slot));
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
        set_state(CHECK_ROOM_ROOT_CHOICE);
        number_input->close();
        number_input = NULL;
    }
    if (number_input != NULL && number_input->is_cancelled()) {
        display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
        set_state(CHECK_ROOM_DEPOSIT_CHOICE);
        number_input->close();
        number_input = NULL;
    }
}

void TCheckRoomSequence::begin_meseta_withdrawal() {
    s32 bank_meseta = get_room_data(get_split_screen_slot());
    s32 amount;
    if (bank_meseta > 0) {
        amount = MESETA_MAX - player->get_actor_meseta();
        amount = (amount < bank_meseta) ? amount : bank_meseta;
        if (amount > 0) {
            if (number_input == NULL) {
                number_input =
                    new TWindowInputNumber(get_window_layout_position(43), 1, amount, 1, get_player_entity_id());
                if (number_input != NULL && get_active_view_count() > 2) {
                    number_input->set_scale(0.75f, 0.75f);
                }
            }
            reset_controller_input_state();
            display_shop_message(SHOP_TEXT_CHECK_ROOM_MESETA_WITHDRAW_AMOUNT, 1);
            set_state(CHECK_ROOM_ACCEPT_MESETA_WITHDRAWAL);
            return;
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_WALLET_FULL, 1);
        error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
        error_return_state = CHECK_ROOM_ROOT_CHOICE;
        set_state(CHECK_ROOM_ERROR_ACK);
        return;
    }
    display_shop_message(SHOP_TEXT_CHECK_ROOM_NO_MESETA_DEPOSITED, 1);
    error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
    error_return_state = CHECK_ROOM_ROOT_CHOICE;
    set_state(CHECK_ROOM_ERROR_ACK);
}

void TCheckRoomSequence::accept_meseta_withdrawal() {
    s32 amount;
    s32 slot;
    if (number_input != NULL && number_input->is_confirmed()) {
        amount = number_input->get_value();
        slot = get_split_screen_slot();
        bank_debit_meseta(amount, slot);
        player->add_meseta(amount);
        copy_bank_to_card_window(slot);
        if (deposit_window != NULL) {
            deposit_window->set_meseta(get_room_data(slot));
        }
        display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
        set_state(CHECK_ROOM_ROOT_CHOICE);
        number_input->close();
        number_input = NULL;
    }
    if (number_input != NULL && number_input->is_cancelled()) {
        display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
        set_state(CHECK_ROOM_WITHDRAW_CHOICE);
        number_input->close();
        number_input = NULL;
    }
}

void TCheckRoomSequence::open_get_item_window() {
    TShopGetItemWindow *window = new TShopGetItemWindow(tl_05, this, player);
    window->on_close = notify_quest_list_vm;
    window->on_empty = init_check;
    reset_controller_input_state();
    set_state(CHECK_ROOM_ITEM_WINDOW_OPEN);
}

void TCheckRoomSequence::open_delete_item_window() {
    TShopDeleteItemWindow *window = new TShopDeleteItemWindow(tl_05, this, player);
    window->on_close = notify_quest_list_vm;
    window->on_empty = init_check;
    reset_controller_input_state();
    set_state(CHECK_ROOM_ITEM_WINDOW_OPEN);
}

void TCheckRoomSequence::handle_error_ack() {
    if (is_message_ready() && (is_decide_pressed() || is_cancel_pressed())) {
        display_shop_message(error_return_text_id, 1);
        set_state(error_return_state);
    }
}

void TCheckRoomSequence::wait_for_item_window() {}

void TCheckRoomSequence::notify_quest_list_vm(TShopWindowBase *sequence) {
    if (sequence != NULL) {
        sequence->display_shop_message(SHOP_TEXT_ANY_OTHER_HELP, 1);
        sequence->set_state(CHECK_ROOM_ROOT_CHOICE);
    }
}

void TCheckRoomSequence::init_check(TShopWindowBase *sequence) {
    if (sequence != NULL) {
        error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
        error_return_state = CHECK_ROOM_ROOT_CHOICE;
        sequence->set_state(CHECK_ROOM_ERROR_ACK);
    }
}

void TCheckRoomSequence::finish_room_check(TShopWindowBase *sequence) {
    if (sequence != NULL) {
        sequence->display_shop_message(SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP, 1);
    }
    if (sequence != NULL) {
        sequence->set_state(CHECK_ROOM_ROOT_CHOICE);
    }
}

void TCheckRoomSequence::init_check_params(TShopWindowBase *sequence) {
    error_return_text_id = SHOP_TEXT_CHECK_ROOM_ANY_OTHER_HELP;
    error_return_state = CHECK_ROOM_ROOT_CHOICE;
    if (sequence != NULL) {
        sequence->set_state(CHECK_ROOM_ERROR_ACK);
    }
}

void TCheckRoomSequence::close_extra_window() {
    if (extra_window) {
        extra_window->close();
        extra_window = 0;
    }
}

s32 TCheckRoomSequence::check_room_ready() {
    if (is_split_screen_active() == 0) {
        return 1;
    }
    return get_game_play_mode() == GAME_PLAY_MODE_NORMAL ? 1 : 0;
}

s32 TCheckRoomSequence::read_target_slot_from_buttons(u32 held) {
    s32 which;
    s32 own;
    s32 count;
    s32 i;
    // Reaching another character's bank is only safe in offline single-screen
    // play, where the whole character file is resident and card-backed.
    if (is_split_screen() || is_online() || !TAdSinglePlyChrSelectGC::is_ready()) {
        return check_room_own_slot();
    }
    if ((held & BUTTON_L) && (held & BUTTON_R)) {
        which = 3;
    } else if (held & BUTTON_R) {
        which = 2;
    } else if (held & BUTTON_L) {
        which = 1;
    } else {
        return check_room_own_slot();
    }
    // which (1..3) selects the 1st/2nd/3rd memory-card slot other than the
    // player's own, in ascending slot order.
    own = check_room_own_slot();
    count = 0;
    for (i = 0; i < 4; i++) {
        if (i == own) {
            continue;
        }
        count++;
        if (count == which) {
            return i;
        }
    }
    return own;
}

s32 TCheckRoomSequence::switch_target_slot(s32 card_slot) {
    s32 own = check_room_own_slot();
    s32 ss;
    if (card_slot == check_room_card_slot) {
        return 1;
    }
    if (card_slot != own) {
        if (is_split_screen() || is_online() || card_character_save_buffer == NULL ||
            !card_character_save_buffer->is_entry_valid(card_slot)) {
            return 0;
        }
    }
    ss = get_split_screen_slot();
    // Flush the bank currently in the working buffer to its own record, then
    // load the newly selected bank in its place.
    copy_bank_to_card_window(ss);
    check_room_card_slot = card_slot;
    copy_bank_from_card_window(ss);
    if (deposit_window != NULL) {
        deposit_window->set_meseta(get_room_data(ss));
    }
    if (card_slot == own) {
        display_shop_message(SHOP_TEXT_CHECK_ROOM_WELCOME, 1);
    } else {
        display_message(check_room_target_bank_message(card_slot), 1);
    }
    return 1;
}
