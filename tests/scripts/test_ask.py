# app.ask without a window (setsquare-cli): the defaults, so a plugin runs on as it would.
v = app.ask("Spur gear", module=1.0, teeth=20, metric=True, name="G1", profile=["standard", "stub"])
assert v == {"module": 1.0, "teeth": 20, "metric": True, "name": "G1", "profile": "standard"}, v
try:
    app.ask("Bad", thing=None)
    raise AssertionError("None isn't a kind of field")
except TypeError as e:
    assert "thing" in str(e), e
print("ok")
