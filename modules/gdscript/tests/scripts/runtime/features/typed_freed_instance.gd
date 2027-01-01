# Previously freed instances can be used wherever an object type is expected. They are replaced with `null`.

class A extends Node:
	pass

var member_native: Node
var member_script: A

func take_native(node: Node) -> void:
	print(is_instance_valid(node))

func take_script(a: A) -> void:
	print(is_instance_valid(a))

func return_native(node: Variant) -> Node:
	return node

func return_script(a: Variant) -> A:
	return a

func subtest_native():
	var x = Node.new()
	x.free()
	var typed: Node = x
	print(is_instance_valid(typed))
	var dict := { "node": x }
	typed = dict["node"]
	print(is_instance_valid(typed))
	set("member_native", x)
	print(is_instance_valid(member_native))
	@warning_ignore("unsafe_call_argument")
	take_native(x)
	take_native.call(x)
	print(is_instance_valid(return_native(x)))
	var lambda := func (node: Node): print(is_instance_valid(node))
	lambda.call(x)
	lambda.bind(x).call()
	print("end subtest_native")

func subtest_script():
	var x = A.new()
	x.free()
	var typed: A = x
	print(is_instance_valid(typed))
	set("member_script", x)
	print(is_instance_valid(member_script))
	@warning_ignore("unsafe_call_argument")
	take_script(x)
	take_script.call(x)
	print(is_instance_valid(return_script(x)))
	print("end subtest_script")

# Native methods with typed arguments don't validate them, so they must never get a freed instance.
func return_material(material: Variant) -> Material:
	return material

func set_texture(sprite: Sprite2D, texture: Texture2D) -> void:
	sprite.set_texture(texture)

func subtest_native_calls():
	var x = Node.new()
	x.free()
	var typed: Node = x
	print(typed)
	print(member_native)

	var sprite := Sprite2D.new()
	var texture: Texture2D = x
	sprite.set_texture(texture)
	print(sprite.texture)
	set_texture.call(sprite, x)
	print(sprite.texture)
	sprite.set_material(return_material(x))
	print(sprite.material)
	sprite.free()
	print("end subtest_native_calls")

func test():
	subtest_native()
	subtest_script()
	subtest_native_calls()
