return {
    notify = function(ctx)
        assert(ctx:action("ShowMessage", {Text="SFMessageLua"}))
    end,
}
