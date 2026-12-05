// SPDX-License-Identifier: MIT

import java.lang.ref.WeakReference;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

public final class SurfaceLifecycleTest {
	public static void main(String[] args) throws Exception {
		Class<?> view = Class.forName("org.godotengine.godot.gl.GLSurfaceView");
		Class<?> threadClass = Class.forName(view.getName() + "$GLThread");
		var constructor = threadClass.getDeclaredConstructor(WeakReference.class);
		constructor.setAccessible(true);
		Thread renderer = (Thread) constructor.newInstance(new WeakReference<>(null));
		Object monitor = field(view, "sGLThreadManager").get(null);
		Field bad = field(threadClass, "mSurfaceIsBad");
		Method create = method(threadClass, "surfaceCreated");
		Method destroy = method(threadClass, "surfaceDestroyed");
		Method enqueue = method(threadClass, "queueEvent", Runnable.class);

		// Keep the viewport unsized so the real render loop processes lifecycle
		// events without requesting an EGL context or a device surface.
		create.invoke(renderer);
		renderer.start();
		try {
			awaitRenderLoop(renderer, enqueue);
			synchronized (monitor) {
				bad.setBoolean(renderer, true);
			}
			awaitRenderLoop(renderer, enqueue);
			checkBadSurface(renderer, monitor, bad, true, "An unreplaced bad surface must stay bad");

			destroy.invoke(renderer);
			awaitRenderLoop(renderer, enqueue);
			checkBadSurface(renderer, monitor, bad, false, "A destruction processed on its own must clear the failure");
			create.invoke(renderer);
			awaitRenderLoop(renderer, enqueue);

			// Reproduce a failed swap followed by both UI callbacks before the
			// render loop can observe the interval without a SurfaceView surface.
			synchronized (monitor) {
				bad.setBoolean(renderer, true);
				destroy.invoke(renderer);
				create.invoke(renderer);
			}
			awaitRenderLoop(renderer, enqueue);
			checkBadSurface(renderer, monitor, bad, false, "Coalesced destruction and creation must clear the failure");
			System.out.println("ANDROID_SURFACE_LIFECYCLE_PASS");
		} finally {
			renderer.interrupt();
			renderer.join(3000);
		}
	}

	private static Field field(Class<?> owner, String name) throws ReflectiveOperationException {
		Field field = owner.getDeclaredField(name);
		field.setAccessible(true);
		return field;
	}

	private static Method method(Class<?> owner, String name, Class<?>... arguments) throws ReflectiveOperationException {
		Method method = owner.getDeclaredMethod(name, arguments);
		method.setAccessible(true);
		return method;
	}

	private static void awaitRenderLoop(Thread renderer, Method enqueue) throws Exception {
		CountDownLatch dispatched = new CountDownLatch(1);
		enqueue.invoke(renderer, (Runnable) dispatched::countDown);
		if (!dispatched.await(3, TimeUnit.SECONDS)) {
			throw new AssertionError("The render thread did not dispatch the test event");
		}
		long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(3);
		while (renderer.getState() != Thread.State.WAITING) {
			if (System.nanoTime() >= deadline) {
				throw new AssertionError("The render thread did not return to its lifecycle wait");
			}
			Thread.sleep(1);
		}
	}

	private static void checkBadSurface(Thread renderer, Object monitor, Field bad,
			boolean expected, String message) throws IllegalAccessException {
		synchronized (monitor) {
			if (bad.getBoolean(renderer) != expected) {
				throw new AssertionError(message);
			}
		}
	}
}
