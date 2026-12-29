local Calls = {
    extends = "Node",
    class_name = "CallFixture",
    check_call = function(self, obj)
        obj.set_meta("step", 7)
        local ok, result = pcall(function()
            obj:get_instance_id()
            return "continued"
        end)
        if not ok then
            local msg = tostring(result)
            if string.find(msg, "get_instance_id", 1, true) and string.find(msg, "dot instead of a colon", 1, true) and string.find(msg, "calls.luau:7", 1, true) then
                return "strict"
            end
            return msg
        end
        return result
    end,
}
return gdclass(Calls)

