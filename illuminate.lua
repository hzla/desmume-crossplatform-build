local PID_POINTER_ADDR = 0x02101D2C
local PARTY_OFFSET = 0xD094
local PARTY_MON_SIZE = 236

local last_party_base = nil
local last_slot_info = {}

print("[illuminate] loaded; logging party ability-slot changes to Lua console")

local function log_slot(slot, personality, ability_slot)
    local key = string.format("%08X:%d", personality, ability_slot)
    if last_slot_info[slot] ~= key then
        last_slot_info[slot] = key
        print(string.format(
            "[illuminate] party %d pid=%08X ability_slot=%d",
            slot,
            personality,
            ability_slot
        ))
    end
end

gui.register(function()
    local pid_base = memory.readdword(PID_POINTER_ADDR)
    local party_base = pid_base + PARTY_OFFSET

    if last_party_base ~= party_base then
        last_party_base = party_base
        last_slot_info = {}
        print(string.format(
            "[illuminate] pid_base=%08X party_base=%08X",
            pid_base,
            party_base
        ))
    end

    local party_data = memory.readbyterange(party_base, PARTY_MON_SIZE * 6)
    local controls = memory.readbyte(0x4000131)
    for i = 1, 6 do
        local member_data = (i - 1) * PARTY_MON_SIZE
        local b1 = party_data[member_data + 1]
        local b2 = party_data[member_data + 2]
        local b3 = party_data[member_data + 3]
        local b4 = party_data[member_data + 4]

        if b1 == nil or b2 == nil or b3 == nil or b4 == nil then
            if last_slot_info[i] ~= "unreadable" then
                last_slot_info[i] = "unreadable"
                print(string.format("[illuminate] party %d unreadable at %08X", i, party_base + member_data))
            end
        else
            local personality = b1 + (b2 * 0x100) + (b3 * 0x10000) + (b4 * 0x1000000)
            if personality ~= 0 then
                local ability_slot = personality % 2 + 1
                log_slot(i, personality, ability_slot)

                if controls%2 == 0 then
                    gui.text(10, 10 + (i - 1) * 15, "Party member " .. i .. " ability slot: " .. ability_slot)
                end
            elseif last_slot_info[i] ~= "empty" then
                last_slot_info[i] = "empty"
                print(string.format("[illuminate] party %d empty", i))
            end
        end
    end
end)
